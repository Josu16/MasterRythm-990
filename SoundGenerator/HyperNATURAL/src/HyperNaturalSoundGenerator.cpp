//
// myclass.cpp
//

#ifndef MIN
#define MIN(a,b) (((a) < (b)) ? (a) : (b))
#endif

#include "HyperNaturalSoundGenerator.h"
#include "config.h"

#define PARTITION	"umsd1-1"
#define FILENAME	"circle.txt"
#define NSAMPLES 3

#ifdef USE_VCHIQ_SOUND
	#include <vc4/sound/vchiqsoundbasedevice.h>
#endif

#define DRIVE		"USB:"

#if WRITE_FORMAT == 0
	#define FORMAT		SoundFormatUnsigned8
	#define TYPE		u8
	#define TYPE_SIZE	sizeof (u8)
	#define FACTOR		((1 << 7)-1)
	#define NULL_LEVEL	(1 << 7)
#elif WRITE_FORMAT == 1
	#define FORMAT		SoundFormatSigned16
	#define TYPE		s16
	#define TYPE_SIZE	sizeof (s16)
	#define FACTOR		((1 << 15)-1)
	#define NULL_LEVEL	0
#elif WRITE_FORMAT == 2
	#define FORMAT		SoundFormatSigned24
	#define TYPE		s32
	#define TYPE_SIZE	(sizeof (u8)*3)
	#define FACTOR		((1 << 23)-1)
	#define NULL_LEVEL	0
#endif

static const char FromKernel[] = "HNSoundGenerator";
static const char fromC1[] = "C1";
static const char fromC2[] = "C2";
static const char fromC3[] = "C3";

HyperNaturalSoundGenerator::HyperNaturalSoundGenerator (CSoundBaseDevice &sound, CLogger &logger, CScheduler &scheduler, CDeviceNameService	&m_DeviceNameService, CSerialDevice &m_Serial, CTimer &m_Timer, CMemorySystem *pMemorySystem, CActLED	m_ActLED)
:
CMultiCoreSupport (pMemorySystem), m_pSound(sound), m_Logger(logger), m_Scheduler(scheduler), m_DeviceNameService(m_DeviceNameService), m_Serial(m_Serial), m_Timer(m_Timer), m_ActLED(m_ActLED)
{
   // configure sound device
	if (!m_pSound.AllocateQueue (QUEUE_SIZE_MSECS)) // Creación o asignación de tamaño de buffer de audio en MS (100)
	{
		m_Logger.Write (FromKernel, LogPanic, "No se pudo ubicar la cola de sonido");
	}

	m_pSound.SetWriteFormat (FORMAT, WRITE_CHANNELS); // debe determinar cómo va a enviar los paquetes de bytes (en fn a los canales y bit depth)

	nQueueSizeFrames = m_pSound.GetQueueSizeFrames (); // se obtiene el tamaño del buffer pero en frames

   m_Logger.Write (FromKernel, LogNotice, "__Dispositivo de sonido configurado__"); // no se puede poner logger en la construcción de la clase, TODO: REvisar por que

	totalSizeWavRoom = 0;
	totalSamples = 0;
	usedSizeWavRoom = 0;

	m_pSound.RegisterNeedDataCallback(
		&HyperNaturalSoundGenerator::OnNeedDataAdapter,
		this
  	);

  	//   inicializa todo a “no asignado”
	for(int i = 0; i < NUM_NOTES; ++i)
		m_NoteToSample[i] = -1;
}

void HyperNaturalSoundGenerator::CharReceivedHandler(u8 nChar, int nStatus, void *pParam)
{
    auto &sg = *static_cast<HyperNaturalSoundGenerator *>(pParam);
    if (nStatus != 0) {
        sg.parser.reset();
        return;
    }

    HN::Command cmd;
    if (!sg.parser.push(nChar, cmd)) return;
    // La IRQ sólo valida y encola. El audio consume notas y ganancias en orden.
    sg.m_SpinLock.Acquire();
    if (cmd.type == HN::List) {
        sg.catalogRequested = true;
    } else {
        int idx = sg.m_NoteToSample[cmd.note];
        int next = (sg.pendingHead + 1) % MAX_PENDING_NOTES;
        if (idx >= 0 && idx < sg.totalInstruments && sg.instruments[idx].numberLayers > 0
            && next != sg.pendingTail) {
            sg.pendingCommands[sg.pendingHead] = cmd;
            sg.pendingHead = next;
        }
    }
    sg.m_SpinLock.Release();
}

int HyperNaturalSoundGenerator::samplesCheck() {
   int numberWrongFiles = 0;

   // APERTURA DE ARCHIVOS
	m_Logger.Write (FromKernel, LogNotice, "Compile time: " __DATE__ " " __TIME__);


	// Mount file system
	if (f_mount (&m_FileSystem, DRIVE, 1) != FR_OK)
	{
		m_Logger.Write (FromKernel, LogPanic, "No se pudo montar la partición: %s", DRIVE);
	}
	else {
		m_Logger.Write (FromKernel, LogNotice, "SE MONTÓ la partición: %s", DRIVE);
	}

	// numberWavs = 0;

	ProcessDirectory(DRIVE, "");


	for (int i = 0; i < totalInstruments; i++) {
		for (int j = 0; j < MAX_SAMPLE_LAYERS; j++) {

			if (instruments[i].nombreSample[j][0] == '\0') continue; // para omitir espacios en blanco en las capas.

			FIL file;
			UINT bytesRead;
			FRESULT res;
			WAVHeader header;
			CString fullPath;

			m_Logger.Write (FromKernel, LogNotice, "Wav: %s ", instruments[i].nombreSample[j]);
			fullPath.Format("%s/%s/%s", DRIVE, instruments[i].nombre, instruments[i].nombreSample[j]);

			// unsigned sample = m_FileSystem.FileOpen(wavMemory[j].nombre);
			res = f_open(&file, fullPath , FA_READ);

			m_Logger.Write (FromKernel, LogNotice, "Abierto: %s ", instruments[i].nombreSample[j]);
			char wavHeader[44];

			// unsigned nEntryFile = m_FileSystem.FileRead(sample, wavHeader, 44);
			res = f_read(&file, wavHeader, 44, &bytesRead);
			if (res != FR_OK) {
				f_close(&file);
				numberWrongFiles ++;
				m_Logger.Write (FromKernel, LogError, "Error al abrir el header");
			}
			else if (bytesRead != 44)
			{
				f_close(&file);
				numberWrongFiles ++;
				m_Logger.Write(FromKernel, LogError, "El header del archivo WAV tiene un tamaño inesperado: %u bytes leídos, se esperaban %u bytes", bytesRead, (unsigned)sizeof(wavHeader));
			}
			else {
				// Opcional: Validar que la estructura tenga el tamaño correcto (44 bytes)
				if (sizeof(WAVHeader) != 44)
				{
					f_close(&file);
					numberWrongFiles++;
					m_Logger.Write(FromKernel, LogError, "El tamaño de la estructura WAVHeader es %u bytes, se esperaba 44 bytes", (unsigned)sizeof(WAVHeader));
				}

				// Mapear los datos leídos en nuestra estructura
				
				memcpy(&header, wavHeader, sizeof(header));

				// Convertir los campos de 4 bytes en cadenas nulas terminadas
				char chunkID[5], format[5], subChunk1ID[5], subChunk2ID[5];
				memcpy(chunkID, header.chunkID, 4);
				chunkID[4] = '\0';
				memcpy(format, header.format, 4);
				format[4] = '\0';
				memcpy(subChunk1ID, header.subChunk1ID, 4);
				subChunk1ID[4] = '\0';
				memcpy(subChunk2ID, header.subChunk2ID, 4);
				subChunk2ID[4] = '\0';

				// Imprimir toda la información del header
				m_Logger.Write(FromKernel, LogNotice, "Información completa del header WAV:");
				m_Logger.Write(FromKernel, LogNotice, "  Chunk ID: %s", header.chunkID);
				m_Logger.Write(FromKernel, LogNotice, "  Chunk Size: %u", header.chunkSize);
				m_Logger.Write(FromKernel, LogNotice, "  Format: %s", header.format);
				m_Logger.Write(FromKernel, LogNotice, "  Subchunk1 ID: %s", header.subChunk1ID);
				m_Logger.Write(FromKernel, LogNotice, "  Subchunk1 Size: %u", header.subChunk1Size);
				m_Logger.Write(FromKernel, LogNotice, "  Audio Format: %u", header.audioFormat);
				m_Logger.Write(FromKernel, LogNotice, "  Número de canales: %u", header.numChannels);
				m_Logger.Write(FromKernel, LogNotice, "  Frecuencia de muestreo: %u", header.sampleRate);
				m_Logger.Write(FromKernel, LogNotice, "  Byte Rate: %u", header.byteRate);
				m_Logger.Write(FromKernel, LogNotice, "  Block Align: %u", header.blockAlign);
				m_Logger.Write(FromKernel, LogNotice, "  Bits per Sample: %u", header.bitsPerSample);
				m_Logger.Write(FromKernel, LogNotice, "  Subchunk2 ID: %s", header.subChunk2ID);
				m_Logger.Write(FromKernel, LogNotice, "  ----Subchunk2 Size: %u", header.subChunk2Size);

				// Validar que el contenido del header tenga el formato esperado
				if (strncmp(header.chunkID, "RIFF", 4) != 0)
				{
					m_Logger.Write(FromKernel, LogError, "Error: Chunk ID no es 'RIFF'");
				}
				if (strncmp(header.format, "WAVE", 4) != 0)
				{
					m_Logger.Write(FromKernel, LogError, "Error: Format no es 'WAVE'");
				}
				if (header.subChunk1Size != 16)
				{
					m_Logger.Write(FromKernel, LogError, "Error: Subchunk1 Size es %u, se esperaba 16 para PCM", header.subChunk1Size);
				}
				if (header.audioFormat != 1)
				{
					m_Logger.Write(FromKernel, LogError, "Error: Audio Format es %u, se esperaba 1 para PCM", header.audioFormat);
				}	

				
				// Verificación de alineación de datos
				if (header.subChunk2Size % 4 != 0) {
					f_close(&file);
					m_Logger.Write(FromKernel, LogError, "Tamaño de datos del WAV %s NO es múltiplo de 4: %u", instruments[i].nombreSample[j], header.subChunk2Size);
					return -1; // O maneja el error apropiadamente
				}
				else {
					m_Logger.Write(FromKernel, LogNotice, "Sample correcto");
				}
				//     // Aquí podrías procesar los datos de audio...
				totalSizeWavRoom += header.subChunk2Size;
				// sampleInfo[j].sampleSize = header.subChunk2Size;
				instruments[i].samples[j].sampleSize = header.subChunk2Size;
				totalSamples ++;
			}
			// cierre del archivo
			res = f_close(&file);
			if (res != FR_OK) {
					m_Logger.Write(FromKernel, LogPanic, "No se pudo cerrar el archivo '%s': FRESULT=%d", instruments[i].nombreSample[j], res);
					numberWrongFiles++;
			}
			
		}
	}

	loadSamplesOnRAM();

	f_mount(0, DRIVE, 0); // Desmontar la unidad

	return numberWrongFiles;
}

void HyperNaturalSoundGenerator::ProcessDirectory(const char *path, const char *parentPath) {
	DIR dir;
	FILINFO fno;
	FRESULT res;

	// Abrir directorio raíz
   res = f_opendir(&dir, path);
	if (res == FR_OK) {
		// Leer entradas una por una
		for (;;) {
			res = f_readdir(&dir, &fno);
			if (res != FR_OK || fno.fname[0] == 0) {
				// m_Logger.Write(FromKernel, LogWarning, "Fin de la lista");
				break; // Error o fin del directorio
			}

			// Omitir entradas ocultas y de sistema
			if (fno.fattrib & (AM_HID | AM_SYS)) continue;

			// Construir la ruta completa
			CString FullPath;
			FullPath.Format("%s/%s", path, fno.fname); // primera entrada del raíz
			m_Logger.Write(FromKernel, LogWarning, "Entrada en cuestion: %s", (const char *) FullPath);

			// Mostrar nombre y tipo
			if (fno.fattrib & AM_DIR) {
				m_Logger.Write(FromKernel, LogWarning, "Directorio %s", fno.fname);
                if (totalInstruments >= MAX_INSTRUMENTS || strlen(fno.fname) >= MAX_SIZE_INSTRUMENT_NAME) {
                    m_Logger.Write(FromKernel, LogPanic, "Directorio fuera de limites: %s", fno.fname);
                    return;
                }
                strcpy(instruments[totalInstruments].nombre, fno.fname); // NOMBRE DEL INSTRUMENTO
				ProcessDirectory((const char *) FullPath, fno.fname);
				totalInstruments ++;
			} else {
				m_Logger.Write (FromKernel, LogNotice, "Nombre del archivo %s ", fno.fname);
				int index = extractNumber(fno.fname);
				m_Logger.Write (FromKernel, LogNotice, "WAV WARDADO %s ", fno.fname);
                if (totalInstruments >= MAX_INSTRUMENTS || index < 1 || index > MAX_SAMPLE_LAYERS ||
                    strlen(fno.fname) >= sizeof(instruments[0].nombreSample[0])) {
                    m_Logger.Write(FromKernel, LogWarning, "Sample fuera de limites: %s", fno.fname);
                    continue;
                }
                strcpy(instruments[totalInstruments].nombreSample[index-1], fno.fname);
			}
		}
		f_closedir(&dir); // Cerrar directorio
	}
	else {
		m_Logger.Write (FromKernel, LogPanic, "ERROR AL MONTAR EL DIR %s: ", res);
	}
}

bool HyperNaturalSoundGenerator::loadSamplesOnRAM() {

	// cargar los samples en RAM

	m_Logger.Write (FromKernel, LogNotice, "Tamaño total reservado: %d", totalSizeWavRoom);
	wavRoom = new u8[totalSizeWavRoom];
	// int currentWavPosition = 0;

	for (int i = 0; i < totalInstruments; i++ ) { 
		for (int j = 0; j < MAX_SAMPLE_LAYERS; j++) {
			if (instruments[i].nombreSample[j][0] == '\0') continue;

			FIL file;
			UINT bytesRead;
			FRESULT res;
			CString fullPath;

			fullPath.Format("%s/%s/%s", DRIVE, instruments[i].nombre, instruments[i].nombreSample[j]);
			// unsigned sample = m_FileSystem.FileOpen(wavMemory[wavIndex].nombre);

			res = f_open(&file, fullPath , FA_READ);

			char wavHeader[44];
			// unsigned nEntryFile = m_FileSystem.FileRead(sample, wavHeader, 44);
			res = f_read(&file, wavHeader, 44, &bytesRead);

			if (res != FR_OK) {
				f_close(&file);
				m_Logger.Write (FromKernel, LogError, "Error al abrir el header");
			}

			// Comienza la lectura desde la USB.
			// int remainingBytes = sampleInfo[wavIndex].sampleSize;
			int remainingBytes = instruments[i].samples[j].sampleSize;
			int maxBlockRead = 1000000;
			// int indexReadingSample = 0;
			while (remainingBytes > 0) {
				int nBytesToRead = remainingBytes > maxBlockRead ? maxBlockRead : remainingBytes;
				u8 subchunk2[nBytesToRead];
				// unsigned int chunkWavFile = m_FileSystem.FileRead(sample, subchunk2, nBytesToRead);
				res = f_read(&file, subchunk2, nBytesToRead, &bytesRead);
				if (res != FR_OK) {
					m_Logger.Write (FromKernel, LogPanic, "Error al leer fragmento de audio");
				}
				else {
					// COMIENZA CARGA DE ARCHIVOS

					// sampleInfo[wavIndex].startIndex = usedSizeWavRoom;
					instruments[i].samples[j].startIndex = usedSizeWavRoom;
					for (int loadWavIndex = 0; loadWavIndex < nBytesToRead; loadWavIndex++) {
						wavRoom[usedSizeWavRoom] = subchunk2[loadWavIndex];
						usedSizeWavRoom ++;
					}

					// FINALIZA CARGA DE ARCHIVOS
					// m_Logger.Write (FromKernel, LogNotice, "Se leyeron: %d", chunkWavFile);
				}
				remainingBytes -= nBytesToRead;
			}
			
			m_Logger.Write (FromKernel, LogNotice, "\t Aarchivo leído. Memoria de wav usada acumulada %d", usedSizeWavRoom);
			m_Logger.Write (FromKernel, LogNotice, " -Índice de inicio %d", instruments[i].samples[j].startIndex);
			m_Logger.Write (FromKernel, LogNotice, " -Tamaño del sample %d", instruments[i].samples[j].sampleSize);
			// cierre del archivo
			res = f_close(&file);
			if (res != FR_OK) {
					m_Logger.Write(FromKernel, LogPanic, "No se pudo cerrar el archivo '%s': FRESULT=%d", instruments[i].nombreSample[j], res);
			}
			instruments[i].numberLayers++;
		}
	}
	assignNoteToSample();
	m_Serial.RegisterCharReceivedHandler(CharReceivedHandler, this);

	return true;
}


void HyperNaturalSoundGenerator::sendLine(const char *line) {
    CString text(line);
    text += '\n';
    unsigned offset = 0;
    while (offset < text.GetLength()) {
        int written = m_Serial.Write(text.c_str() + offset, text.GetLength() - offset);
        if (written < 0) return;
        offset += written;
        if (offset < text.GetLength()) WaitForInterrupt();
    }
}

void HyperNaturalSoundGenerator::sendInstrumentInfo() {
    // Texto para compartir el canal de vuelta con los logs de Circle.
    sendLine("\n@HN BEGIN");
    unsigned count = 0, sum = 0;
    CString line;
    for (int note = 0; note < NUM_NOTES; ++note) {
        int idx = m_NoteToSample[note];
        if (idx < 0 || idx >= totalInstruments || instruments[idx].numberLayers <= 0) continue;

        m_SpinLock.Acquire();
        float gain = instruments[idx].instrumentGain;
        m_SpinLock.Release();
        unsigned level = static_cast<unsigned>(gain * 127.0f + 0.5f);
        line.Format("@HN %u %u %s", static_cast<unsigned>(note), level, instruments[idx].nombre);
        sum = HN::catalogSum(sum, line.c_str());
        sendLine(line.c_str());
        ++count;
    }
    line.Format("@HN END %u %u", count, sum);
    sendLine(line.c_str());
}

void HyperNaturalSoundGenerator::loop() {

	// 1) Primear unos cuantos frames antes de arrancar
	// Silence buffer estático de CHUNK_SIZE frames:
	static s16 silenceBuf[CHUNK_SIZE * WRITE_CHANNELS] = {0};

	// Total de frames que caben en la cola:
	unsigned totalFrames = nQueueSizeFrames;

	while (totalFrames > 0)
	{
		unsigned block = totalFrames < CHUNK_SIZE
								? totalFrames
								: CHUNK_SIZE;
		unsigned bytes = block * WRITE_CHANNELS * TYPE_SIZE;

		int written = m_pSound.Write(
			reinterpret_cast<const u8*>(silenceBuf),
			bytes
		);
		if (written != (int)bytes)
			m_Logger.Write(FromKernel, LogError,
								"Primeo: sólo escribió %d de %u bytes",
								written, bytes);

		totalFrames -= block;
	}

	// 2) Arrancar el driver
	if (!m_pSound.Start())
		m_Logger.Write(FromKernel, LogPanic, "No se pudo iniciar el dispositivo de audio");
	else {
		m_Logger.Write(FromKernel, LogNotice, "Audio iniciado");
		unsigned framesAvail = m_pSound.GetQueueFramesAvail();
		m_Logger.Write(FromKernel, LogNotice, "-frames iniciales: %d", framesAvail);
	}
	
    readyCore1 = true;
    // Enviar las respuestas fuera de las IRQ de UART y audio.
    for (;;) {
        m_SpinLock.Acquire();
        bool send = catalogRequested;
        catalogRequested = false;
        m_SpinLock.Release();
        if (send) sendInstrumentInfo();
        WaitForInterrupt();
    }
}

void HyperNaturalSoundGenerator::OnNeedDataAdapter(void* ctx)
{
	static_cast<HyperNaturalSoundGenerator*>(ctx)->OnNeedData();
}

u8 HyperNaturalSoundGenerator::determineLayerInstrument(u8 velocity, int numLayers) {
   int rangeSize = 127 / numLayers;
	u8 layer = velocity / rangeSize;
	if (layer >= numLayers) layer = numLayers - 1;
	return layer;
}

void HyperNaturalSoundGenerator::getVelocityRange(int layer, int numLayers, int* vel_min, int* vel_max) {
	// Calcular el tamaño aproximado de cada rango
	int rangeSize = 127 / numLayers;

	// Calcular los límites del rango para la capa dada
	*vel_min = layer * rangeSize;
	*vel_max = (layer + 1) * rangeSize - 1;

	// Ajustar el último rango para que llegue a 127
	if (layer == numLayers - 1) {
		*vel_max = 127;
	}
}

void HyperNaturalSoundGenerator::applyCommand(HN::Command cmd) {
    Instrument &instrument = instruments[m_NoteToSample[cmd.note]];
    if (cmd.type == HN::Gain) {
        instrument.instrumentGain = cmd.value / 127.0f;
        catalogRequested = true;
        return;
    }

    if (instrument.instrumentGain == 0.0f) return;
    for (Voice &voice : m_Voices) {
        if (voice.active) continue;
        u8 layer = determineLayerInstrument(cmd.value, instrument.numberLayers);
        voice.sample = &instrument.samples[layer];
        voice.pos = 0;
        int velMin, velMax;
        getVelocityRange(layer, instrument.numberLayers, &velMin, &velMax);
        float t = (cmd.value - velMin) / static_cast<float>(velMax - velMin);
        float minGain = voice.sample->minGain;
        voice.gain = (minGain + (1.0f - minGain) * t) * instrument.instrumentGain;
        voice.active = true;
        break;
    }
}

void HyperNaturalSoundGenerator::OnNeedData()
{
    m_SpinLock.Acquire();
    while (pendingTail != pendingHead) {
        applyCommand(pendingCommands[pendingTail]);
        pendingTail = (pendingTail + 1) % MAX_PENDING_NOTES;
    }
    m_SpinLock.Release();

	static float mixBuf[CHUNK_SIZE * WRITE_CHANNELS] = {0};

	// Reiniciar el buffer de mezcla a cero
	memset(mixBuf, 0, sizeof(mixBuf)); // imprescindible inicialización, para poder limpiar el buffer.

	// Procesar cada voz activa
	for (int i = 0; i < MAX_VOICES; ++i) {
		m_SpinLock.Acquire ();
		 if (m_Voices[i].active) {
			  Voice& v = m_Voices[i];
			  m_SpinLock.Release ();
			  const SampleOffsets* s = v.sample;

			  // Calcular cuántos frames procesar para este chunk
			  size_t framesToProcess = CHUNK_SIZE;

			  while (framesToProcess > 0) {
					// Calcular frames restantes en el sample
					size_t bytesPerFrame = 4; // 2 canales * 2 bytes por muestra
					size_t totalFramesInWav = s->sampleSize / bytesPerFrame;
					size_t framesPlayed = v.pos / bytesPerFrame;
					size_t framesRemaining = totalFramesInWav - framesPlayed;

					if (framesRemaining == 0) {
						 v.active = false; // El sample ha terminado
						 break;
					}

					// Determinar cuántos frames copiar en esta iteración
					int framesToCopy = (framesToProcess < framesRemaining) ? framesToProcess : framesRemaining;

					for (int j = 0; j < framesToCopy; ++j) {
						 // Obtener el frame estéreo desde wavRoom
						size_t srcIdx = s->startIndex + v.pos;

						if (v.pos + bytesPerFrame > s->sampleSize) {
							m_Logger.Write(FromKernel, LogError, "Índice de acceso fuera de rango: %u", srcIdx);
							v.active = false;
							break;
						}

						// s16 leftSample = static_cast<s16>((wavRoom[srcIdx + 1] << 8) | wavRoom[srcIdx]);
						// s16 rightSample = static_cast<s16>((wavRoom[srcIdx + 3] << 8) | wavRoom[srcIdx + 2]);
						s16* sampleData = reinterpret_cast<s16*>(wavRoom + s->startIndex + v.pos);
						float leftSample = static_cast<float>(sampleData[0]) / 32768.0f; // Normalizar a [-1.0, 1.0]
                	float rightSample = static_cast<float>(sampleData[1]) / 32768.0f;

						// Mezclar en los canales correspondientes
						int outIdx = (CHUNK_SIZE - framesToProcess + j) * WRITE_CHANNELS;
						mixBuf[outIdx] += leftSample * v.gain;     // Canal izquierdo
                	mixBuf[outIdx + 1] += rightSample * v.gain; // Canal derecho

						// Avanzar la posición en bytes
						v.pos += bytesPerFrame;
					}
					framesToProcess -= framesToCopy;
			  }
		 }
		 else 
		 	m_SpinLock.Release ();
	}

	static s16 outputBuf[CHUNK_SIZE * WRITE_CHANNELS] = {0};
	for (size_t i = 0; i < CHUNK_SIZE * WRITE_CHANNELS; ++i) {
		// Escalar de [-1.0, 1.0] a [-32768, 32767] y limitar para evitar recorte
		float sample = mixBuf[i];
		if (sample > 1.0f) sample = 1.0f;
		if (sample < -1.0f) sample = -1.0f;
		outputBuf[i] = static_cast<s16>(sample * 32767.0f);
	}

	// Escribir al dispositivo de sonido
	int nResult = m_pSound.Write(reinterpret_cast<const u8*>(outputBuf), sizeof(outputBuf));
	if (nResult != (int)sizeof(outputBuf)) {
		m_Logger.Write(FromKernel, LogError, "no se pudo escribir el bloque");
	}
}

void HyperNaturalSoundGenerator::assignNoteToSample() {
	m_NoteToSample[36] = 0;   // nota 36 dispara sampleInfo[0]
	instruments[0].instrumentGain = 1.0f;
	instruments[0].samples[0].minGain = 0.3f;
	instruments[0].samples[1].minGain = 0.5f;
	instruments[0].samples[2].minGain = 0.7f;
	instruments[0].samples[3].minGain = 0.7f;
	instruments[0].samples[4].minGain = 0.6f;
	instruments[0].samples[5].minGain = 0.7f;
	
	m_NoteToSample[42] = 2;   // nota 38 dispara sampleInfo[6]
	instruments[2].instrumentGain = 1.0f;
	instruments[2].samples[0].minGain = 0.3f;
	instruments[2].samples[1].minGain = 0.5f;
	instruments[2].samples[2].minGain = 0.7f;
	instruments[2].samples[3].minGain = 0.7f;
	instruments[2].samples[4].minGain = 0.6f;
	instruments[2].samples[5].minGain = 0.7f;
	
	m_NoteToSample[35] = 3;   // nota 38 dispara sampleInfo[6]
	instruments[3].instrumentGain = 1.0f;
	instruments[3].samples[0].minGain = 0.3f;
	instruments[3].samples[1].minGain = 0.5f;
	instruments[3].samples[2].minGain = 0.7f;
	instruments[3].samples[3].minGain = 0.7f;
	instruments[3].samples[4].minGain = 0.6f;
	instruments[3].samples[5].minGain = 0.7f;

	m_NoteToSample[56] = 1;   // nota 38 dispara sampleInfo[6]
	instruments[1].instrumentGain = 1.0f;
	instruments[1].samples[0].minGain = 0.3f;
	instruments[1].samples[1].minGain = 0.5f;
	instruments[1].samples[2].minGain = 0.7f;
	instruments[1].samples[3].minGain = 0.7f;
	instruments[1].samples[4].minGain = 0.6f;
	instruments[1].samples[5].minGain = 0.7f;


	m_NoteToSample[95] = 6;   // quinto slap
	instruments[6].instrumentGain = 0.5f;
	instruments[6].samples[0].minGain = 0.1f;

	
	m_NoteToSample[63] = 4;   // quinto open
	instruments[4].instrumentGain = 0.42f;
	instruments[4].samples[0].minGain = 0.1f;

	
	m_NoteToSample[64] = 5;   // conga open
	instruments[5].instrumentGain = 0.35f;
	instruments[5].samples[0].minGain = 0.1f;

	
	m_NoteToSample[82] = 7;   // maraca 1
	instruments[7].instrumentGain = 0.3f;
	instruments[7].samples[0].minGain = 0.1f;

	
	m_NoteToSample[92] = 8;   // maraca 2
	instruments[8].instrumentGain = 0.3f;
	instruments[8].samples[0].minGain = 0.1f;



	// Depuración
	for (int i = 0; i < totalInstruments; i++) {
		m_Logger.Write (FromKernel, LogNotice, "%d.- Instrumento: %s ",i, instruments[i].nombre);
		// for (int j = 0; j < MAX_SAMPLE_LAYERS; j++) {
		// 	m_Logger.Write (FromKernel, LogNotice, "min gain: %f ", instruments[i].samples[j].minGain);
		// }
	}
}

// Extrae el primer número de una cadena como entero
// Devuelve -1 si no se encuentra un número
int HyperNaturalSoundGenerator::extractNumber(const char *str) {
    const char *p = str;
    int number = 0;
    bool foundDigit = false;

    // Avanzar hasta encontrar un dígito (carácter entre '0' y '9')
    while (*p && (*p < '0' || *p > '9')) {
        p++;
    }

    // Si no se encontraron dígitos, devolver -1
    if (!*p) {
        return -1;
    }

    // Construir el número dígito por dígito
    while (*p >= '0' && *p <= '9') {
        foundDigit = true;
        number = number * 10 + (*p - '0'); // Convertir carácter a valor numérico
        p++;
    }

    return foundDigit ? number : -1;
}

HyperNaturalSoundGenerator::~HyperNaturalSoundGenerator (void)
{
}


/* 
La forma de trabajo de esto es: la biblioteca subyacente inicia el método run en cada core físico
por separado, e, mparámetro nCore identifíca qué núcleo está ejecutándose en el código.

*/
void HyperNaturalSoundGenerator::Run (unsigned nCore)
{
// #ifdef ARM_ALLOW_MULTI_CORE

	switch (nCore)
	{
	case 0:
		// m_Scheduler.Sleep ();
		// Calculate (-2.0, 1.0, -1.0, -0.5, MAX_ITERATION, 0, nQuarterHeight);
		m_Logger.Write (FromKernel, LogNotice, "Nucleo 0");
		break;

	case 1:
		u8 note, velocity;
		while (1) {
			if (readyCore1) {
				note = 8;
				// if (m_Serial.Read(&note, 1) > 0) {
				// 	m_Logger.Write(FromKernel, LogError, "recibido") ;
				// 	// tmpVelocity ++;

				// 	// if (tmpVelocity >= 127 ) {
				// 	// 	tmpVelocity = 1;
				// 	// }

				// 	// TriggerVoice(note, tmpVelocity);
				// 	velocity = 100;
				// 	TriggerVoice(note, velocity);
				// }
			}
		}
		break;

	case 2:
		// while (1) {
			// m_Scheduler.Sleep (5000);
			m_Logger.Write (FromKernel, LogNotice, "Nucleo 2");
		// }
		// m_Scheduler.Sleep ();
		// Calculate (-2.0, 1.0, 0.0, 0.5, MAX_ITERATION, nQuarterHeight*2, nQuarterHeight);
		break;

	case 3:
		// while (1) {
			// m_Scheduler.Sleep (2500);
			m_Logger.Write (FromKernel, LogNotice, "Nucleo 3");
		// }
		// Calculate (-2.0, 1.0, 0.5, 1.0, MAX_ITERATION, nQuarterHeight*3, nQuarterHeight);
		break;
	}
// #else
// 	// Calculate (-2.0, 1.0, -1.0, 1.0, MAX_ITERATION, 0, m_pScreen->GetHeight ());
// #endif
}
#include <SPI.h>
#include <MFRC522.h>
#include <Servo.h>
#include <EEPROM.h>

#define SS_PIN     10
#define RST_PIN     9
#define SERVO_PIN   5
#define LED_VERDE   7
#define LED_ROJO    8
#define BUZZER      4

// Posición de la puerta cerrada. Se deja en 90 (la mitad del recorrido) para que
// haya margen hacia los dos lados. Para afinarla: abre el Monitor Serie (9600),
// escribe un número de 0 a 180 y Enter; el servo va a ese ángulo. Cuando la
// puerta quede bien cerrada, pon aquí ese número y vuelve a subir el código.
#define ANGULO_CERRADA  107

// Cuántos grados se abre y hacia qué lado:
//  -1 = abre bajando el ángulo (90 -> 0)   ·   +1 = abre subiendo (90 -> 180)
// Si abre hacia el lado equivocado, cambia solo el signo.
#define GRADOS_APERTURA 106     // 107 -> 1 (abierta en 1)
#define SENTIDO         -1
#define ANGULO_ABIERTA  constrain(ANGULO_CERRADA + SENTIDO * GRADOS_APERTURA, 0, 180)

// Velocidad de la puerta: milisegundos por cada grado (más grande = más lenta)
#define MS_ABRIR   15     // 90 grados en 1,4 s aprox.
#define MS_CERRAR  30     // 90 grados en 2,7 s aprox.

// ---------------------------------------------------------------------------
// TARJETA MAESTRA
// Las tarjetas se guardan en la EEPROM (memoria del Arduino que no se borra al
// desconectarlo). Primera vez: la primera tarjeta NO registrada que se pase se
// guarda como maestra. Después: pasar la maestra y luego otra tarjeta la añade
// (si no estaba) o la borra (si ya estaba). La maestra no abre la puerta.
// Monitor Serie: "lista" muestra las tarjetas; "borrar" lo deja todo vacío.
// ---------------------------------------------------------------------------
#define FIRMA          0xA5   // marca que dice "la EEPROM ya está preparada"
#define DIR_FIRMA      0
#define DIR_HAY_MAESTRA 1
#define DIR_MAESTRA    2      // 4 bytes
#define DIR_CANTIDAD   6
#define DIR_TARJETAS   7      // 4 bytes por tarjeta
#define MAX_TARJETAS   20
#define TIEMPO_REGISTRO 10000 // ms que espera el modo registro

MFRC522 rfid(SS_PIN, RST_PIN);
Servo puerta;

// Tarjeta que ya funcionaba: queda guardada como tarjeta normal al preparar la EEPROM
byte uidInicial[4] = {0x7A, 0xEE, 0xF2, 0x06};

// Mueve el servo grado a grado para que la puerta no dé el golpe
void mover(int destino, int msPorGrado) {
  if (!puerta.attached()) puerta.attach(SERVO_PIN);   // vuelve a tomar el servo si estaba suelto
  int angulo = puerta.read();
  while (angulo != destino) {
    angulo += (destino > angulo) ? 1 : -1;
    puerta.write(angulo);
    delay(msPorGrado);
  }
}

// Al cerrar, suelta el servo: deja de forzar la posición y no zumba quieto
void cerrar() {
  mover(ANGULO_CERRADA, MS_CERRAR);
  delay(300);          // deja que termine de asentarse
  puerta.detach();
}
void abrir()  { mover(ANGULO_ABIERTA, MS_ABRIR); }

// ---------- Memoria de tarjetas ----------

// Compara el UID leído con 4 bytes guardados en la EEPROM a partir de 'dir'
bool uidIgual(int dir) {
  if (rfid.uid.size != 4) return false;
  for (byte i = 0; i < 4; i++)
    if (EEPROM.read(dir + i) != rfid.uid.uidByte[i]) return false;
  return true;
}

void escribirUid(int dir, const byte *uid) {
  for (byte i = 0; i < 4; i++) EEPROM.update(dir + i, uid[i]);
}

bool hayMaestra() { return EEPROM.read(DIR_HAY_MAESTRA) == 1; }
bool esMaestra()  { return hayMaestra() && uidIgual(DIR_MAESTRA); }
byte cantidad()   { return EEPROM.read(DIR_CANTIDAD); }

// Devuelve la posición de la tarjeta leída en la lista, o -1 si no está
int buscarTarjeta() {
  for (byte i = 0; i < cantidad(); i++)
    if (uidIgual(DIR_TARJETAS + i * 4)) return i;
  return -1;
}

bool esAutorizada() { return buscarTarjeta() >= 0; }

bool agregarTarjeta() {
  byte n = cantidad();
  if (n >= MAX_TARJETAS) return false;
  escribirUid(DIR_TARJETAS + n * 4, rfid.uid.uidByte);
  EEPROM.update(DIR_CANTIDAD, n + 1);
  return true;
}

// Borra la tarjeta 'pos' moviendo la última a su hueco
void quitarTarjeta(int pos) {
  byte n = cantidad();
  int ultima = DIR_TARJETAS + (n - 1) * 4;
  for (byte i = 0; i < 4; i++)
    EEPROM.update(DIR_TARJETAS + pos * 4 + i, EEPROM.read(ultima + i));
  EEPROM.update(DIR_CANTIDAD, n - 1);
}

void guardarMaestra() {
  escribirUid(DIR_MAESTRA, rfid.uid.uidByte);
  EEPROM.update(DIR_HAY_MAESTRA, 1);
}

// Deja la EEPROM como nueva: sin maestra y solo con la tarjeta inicial
void prepararMemoria() {
  EEPROM.update(DIR_FIRMA, FIRMA);
  EEPROM.update(DIR_HAY_MAESTRA, 0);
  escribirUid(DIR_TARJETAS, uidInicial);
  EEPROM.update(DIR_CANTIDAD, 1);
}

void iniciarMemoria() {
  if (EEPROM.read(DIR_FIRMA) != FIRMA || cantidad() > MAX_TARJETAS) prepararMemoria();
}

void imprimirUid(int dir) {
  for (byte i = 0; i < 4; i++) {
    byte b = EEPROM.read(dir + i);
    Serial.print(b < 0x10 ? " 0" : " ");
    Serial.print(b, HEX);
  }
  Serial.println();
}

void mostrarLista() {
  Serial.print("Maestra:");
  if (hayMaestra()) imprimirUid(DIR_MAESTRA);
  else Serial.println(" (ninguna: la proxima tarjeta nueva sera la maestra)");
  Serial.print("Tarjetas registradas: ");
  Serial.println(cantidad());
  for (byte i = 0; i < cantidad(); i++) {
    Serial.print("  ");
    Serial.print(i + 1);
    Serial.print(":");
    imprimirUid(DIR_TARJETAS + i * 4);
  }
}

// ---------- Señales (mismos LED y buzzer) ----------

void senalMaestraNueva() {
  for (byte i = 0; i < 3; i++) {
    digitalWrite(LED_VERDE, HIGH); digitalWrite(LED_ROJO, HIGH);
    tone(BUZZER, 1500, 120);
    delay(200);
    digitalWrite(LED_VERDE, LOW); digitalWrite(LED_ROJO, LOW);
    delay(200);
  }
}

void senalAgregada() {
  digitalWrite(LED_VERDE, HIGH);
  tone(BUZZER, 2500, 100); delay(180);
  tone(BUZZER, 2500, 100); delay(180);
  delay(800);
  digitalWrite(LED_VERDE, LOW);
}

void senalBorrada() {
  digitalWrite(LED_ROJO, HIGH);
  tone(BUZZER, 600, 700);
  delay(1200);
  digitalWrite(LED_ROJO, LOW);
}

void senalError() {   // lista llena o tarjeta no compatible
  for (byte i = 0; i < 5; i++) {
    digitalWrite(LED_ROJO, HIGH); tone(BUZZER, 2000, 60); delay(100);
    digitalWrite(LED_ROJO, LOW);  delay(100);
  }
}

// ---------- Lector ----------

// Si el lector se reinicia (cable flojo o bajón de corriente) la antena queda
// apagada y no vuelve a leer: se revisa cada segundo y se enciende otra vez
void revisarLector() {
  static unsigned long ultima = 0;
  if (millis() - ultima < 1000) return;
  ultima = millis();
  byte version = rfid.PCD_ReadRegister(MFRC522::VersionReg);
  if (version == 0x00 || version == 0xFF) {
    Serial.println("LECTOR SIN COMUNICACION: revisa sus cables");
    rfid.PCD_Init();
  } else if ((rfid.PCD_ReadRegister(MFRC522::TxControlReg) & 0x03) != 0x03) {
    Serial.println("El lector se reinicio: encendido de nuevo");
    rfid.PCD_Init();
  }
}

// Deja la tarjeta en reposo: no se vuelve a leer hasta que se retire y se acerque otra vez
void soltarTarjeta() {
  rfid.PICC_HaltA();
  rfid.PCD_StopCrypto1();
}

void imprimirUidLeido() {
  Serial.print("UID:");
  for (byte i = 0; i < rfid.uid.size; i++) {
    Serial.print(rfid.uid.uidByte[i] < 0x10 ? " 0" : " ");
    Serial.print(rfid.uid.uidByte[i], HEX);
  }
  Serial.println();
}

// Se entra pasando la maestra. La siguiente tarjeta se añade o se borra.
void modoRegistro() {
  Serial.println("MODO REGISTRO: pasa la tarjeta a anadir o borrar (10 s)");
  soltarTarjeta();
  digitalWrite(LED_VERDE, HIGH);
  digitalWrite(LED_ROJO, HIGH);
  tone(BUZZER, 1500, 150);

  unsigned long inicio = millis();
  bool leida = false;
  while (millis() - inicio < TIEMPO_REGISTRO) {
    revisarLector();
    if (rfid.PICC_IsNewCardPresent() && rfid.PICC_ReadCardSerial()) { leida = true; break; }
  }
  digitalWrite(LED_VERDE, LOW);
  digitalWrite(LED_ROJO, LOW);

  if (!leida) {
    Serial.println("Tiempo agotado: sin cambios");
    tone(BUZZER, 800, 200);
    return;
  }

  imprimirUidLeido();
  if (esMaestra()) {
    Serial.println("Maestra otra vez: sin cambios");
    tone(BUZZER, 800, 200);
    delay(500);
  } else if (rfid.uid.size != 4) {
    Serial.println("Tarjeta no compatible (UID de 4 bytes): no se guarda");
    senalError();
  } else {
    int pos = buscarTarjeta();
    if (pos >= 0) {
      quitarTarjeta(pos);
      Serial.println("TARJETA BORRADA");
      senalBorrada();
    } else if (agregarTarjeta()) {
      Serial.println("TARJETA REGISTRADA");
      senalAgregada();
    } else {
      Serial.println("LISTA LLENA: borra alguna tarjeta antes");
      senalError();
    }
  }
  soltarTarjeta();
}

// ---------- Monitor Serie ----------

// Un número de 0 a 180 mueve el servo ahí (calibración); "lista" y "borrar" son comandos
void revisarCalibracion() {
  if (!Serial.available()) return;
  String linea = Serial.readStringUntil('\n');
  linea.trim();
  linea.toLowerCase();
  if (linea.length() == 0) return;

  if (linea == "lista") { mostrarLista(); return; }
  if (linea == "borrar") {
    prepararMemoria();
    Serial.println("Memoria borrada. La proxima tarjeta nueva sera la maestra.");
    mostrarLista();
    return;
  }

  for (unsigned int i = 0; i < linea.length(); i++)
    if (!isDigit(linea[i])) { Serial.println("Comando no valido (usa un angulo, lista o borrar)"); return; }
  int angulo = linea.toInt();
  if (angulo < 0 || angulo > 180) return;
  mover(angulo, MS_CERRAR);
  Serial.print("Servo en ");
  Serial.print(angulo);
  Serial.println(" grados");
}

void setup() {
  Serial.begin(9600);
  Serial.setTimeout(50);
  SPI.begin();
  rfid.PCD_Init();
  pinMode(LED_VERDE, OUTPUT);
  pinMode(LED_ROJO, OUTPUT);
  pinMode(BUZZER, OUTPUT);
  puerta.write(ANGULO_CERRADA);   // arranca cerrada
  puerta.attach(SERVO_PIN);
  delay(500);
  puerta.detach();                // cerrada y suelta, sin zumbido
  iniciarMemoria();
  Serial.println("Sistema listo. Esperando tarjeta...");
  Serial.println("(Calibrar: escribe un angulo de 0 a 180 y Enter. Comandos: lista, borrar)");
  mostrarLista();
}

void loop() {
  revisarLector();
  revisarCalibracion();
  if (!rfid.PICC_IsNewCardPresent()) return;
  if (!rfid.PICC_ReadCardSerial()) return;

  imprimirUidLeido();

  // Primera vez: la primera tarjeta nueva se vuelve la maestra
  if (!hayMaestra() && rfid.uid.size == 4 && !esAutorizada()) {
    guardarMaestra();
    Serial.println("TARJETA MAESTRA GUARDADA");
    senalMaestraNueva();
    soltarTarjeta();
    return;
  }

  if (esMaestra()) {
    modoRegistro();
    return;
  }

  if (esAutorizada()) {
    Serial.println("ACCESO AUTORIZADO");
    digitalWrite(LED_VERDE, HIGH);
    abrir();
    delay(3000);              // abierta 3 segundos
    cerrar();
    delay(600);
    digitalWrite(LED_VERDE, LOW);
  } else {
    Serial.println("ACCESO DENEGADO");
    digitalWrite(LED_ROJO, HIGH);
    for (int i = 0; i < 3; i++) {   // buzzer pasivo
      tone(BUZZER, 2000, 180);
      delay(300);
    }
    delay(1000);
    digitalWrite(LED_ROJO, LOW);
  }
  soltarTarjeta();
}

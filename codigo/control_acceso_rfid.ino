#include <SPI.h>
#include <MFRC522.h>
#include <Servo.h>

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

MFRC522 rfid(SS_PIN, RST_PIN);
Servo puerta;

// UID de la tarjeta autorizada (ejemplo)
byte uidAutorizado[4] = {0x7A, 0xEE, 0xF2, 0x06};

// Mueve el servo grado a grado para que la puerta no dé el golpe
void mover(int destino, int msPorGrado) {
  int angulo = puerta.read();
  while (angulo != destino) {
    angulo += (destino > angulo) ? 1 : -1;
    puerta.write(angulo);
    delay(msPorGrado);
  }
}

void cerrar() { mover(ANGULO_CERRADA, MS_CERRAR); }
void abrir()  { mover(ANGULO_ABIERTA, MS_ABRIR); }

bool esAutorizada() {
  if (rfid.uid.size != 4) return false;
  for (byte i = 0; i < 4; i++)
    if (rfid.uid.uidByte[i] != uidAutorizado[i]) return false;
  return true;
}

void setup() {
  Serial.begin(9600);
  SPI.begin();
  rfid.PCD_Init();
  pinMode(LED_VERDE, OUTPUT);
  pinMode(LED_ROJO, OUTPUT);
  pinMode(BUZZER, OUTPUT);
  puerta.write(ANGULO_CERRADA);   // arranca cerrada
  puerta.attach(SERVO_PIN);
  Serial.println("Sistema listo. Esperando tarjeta...");
  Serial.println("(Calibrar: escribe un angulo de 0 a 180 y Enter)");
}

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

// Calibración: un número de 0 a 180 escrito en el Monitor Serie mueve el servo ahí
void revisarCalibracion() {
  if (!Serial.available()) return;
  int angulo = Serial.parseInt();
  while (Serial.available()) Serial.read();   // descarta el Enter
  if (angulo < 0 || angulo > 180) return;
  mover(angulo, MS_CERRAR);
  Serial.print("Servo en ");
  Serial.print(angulo);
  Serial.println(" grados");
}

void loop() {
  revisarLector();
  revisarCalibracion();
  if (!rfid.PICC_IsNewCardPresent()) return;
  if (!rfid.PICC_ReadCardSerial()) return;

  Serial.print("UID:");
  for (byte i = 0; i < rfid.uid.size; i++) {
    Serial.print(rfid.uid.uidByte[i] < 0x10 ? " 0" : " ");
    Serial.print(rfid.uid.uidByte[i], HEX);
  }
  Serial.println();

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
  rfid.PICC_HaltA();
  rfid.PCD_StopCrypto1();
}

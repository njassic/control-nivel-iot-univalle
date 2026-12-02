
/*
 * Universidad del Valle
 * Proyecto: Monitoreo diferencial de nivel
 * Sensor: MPX5010DP
 * Microcontrolador: ESP32 clasico
 * Entrada ADC: GPIO34
 *
 * Primera practica:
 * Adquisicion local de presion y nivel
 */

const int PIN_SENSOR = 34;

// Divisor de tension
const float R1 = 22000.0;
const float R2 = 15000.0;

// Alimentacion del sensor (medir con multimetro)
const float VS = 5.0;

// Propiedades del agua dulce
const float DENSIDAD = 1000.0; // kg/m3
const float GRAVEDAD = 9.80665; // m/s2

// Numero de lecturas para promediar
const int NUM_MUESTRAS = 30;

void setup() {
  Serial.begin(115200);
  delay(1000);

  analogReadResolution(12);
  analogSetPinAttenuation(PIN_SENSOR, ADC_11db);

  Serial.println("-----------------------------");
  Serial.println("MONITOREO DIFERENCIAL DE NIVEL");
  Serial.println("Sensor: MPX5010DP");
  Serial.println("ESP32 - GPIO34");
  Serial.println("-----------------------------");
}

void loop() {

  // 1. Leer el ADC y promediar
  float suma_mV = 0;

  for (int i = 0; i < NUM_MUESTRAS; i++) {
    suma_mV += analogReadMilliVolts(PIN_SENSOR);
    delay(5);
  }

  // 2. Voltaje en el ADC
  float voltajeADC =
      (suma_mV / NUM_MUESTRAS) / 1000.0;

  // 3. Recuperar el voltaje del sensor
  float voltajeSensor =
      voltajeADC * (R1 + R2) / R2;

  // 4. Convertir voltaje a presion (kPa)
  // Ecuacion nominal del MPX5010DP
  float presion =
      ((voltajeSensor / VS) - 0.04) / 0.09;

  // 5. Nivel hidrostatico equivalente
  // Este calculo requiere montaje apropiado
  float nivel_cm =
      (presion * 1000.0 /
      (DENSIDAD * GRAVEDAD)) * 100.0;

  // 6. Mostrar resultados
  Serial.println("-----------------------------");

  Serial.print("Voltaje ADC: ");
  Serial.print(voltajeADC, 3);
  Serial.println(" V");

  Serial.print("Voltaje sensor: ");
  Serial.print(voltajeSensor, 3);
  Serial.println(" V");

  Serial.print("Presion: ");
  Serial.print(presion, 3);
  Serial.println(" kPa");

  Serial.print("Nivel equivalente: ");
  Serial.print(nivel_cm, 2);
  Serial.println(" cm");

  if (presion < 0 || presion > 10) {
    Serial.println("AVISO: fuera del rango 0-10 kPa");
  }

  delay(1000);
}

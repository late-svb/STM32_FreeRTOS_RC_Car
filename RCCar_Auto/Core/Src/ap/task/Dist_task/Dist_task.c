/*
 * Dist_task.c
 *
 *  Created on: 2026. 11. 13.
 *      Author: kccistc
 *
 *  초음파 센서 3개 측정 (HC-SR04, TIM2 1us 카운트, Echo 는 EXTI)
 *   - 왼쪽: Trig PA8,  Echo PB10 (EXTI10)
 *   - 앞  : Trig PB4,  Echo PB5  (EXTI9_5)
 *   - 오른쪽: Trig PA10, Echo PB3 (EXTI3)
 */

#include "Dist_task.h"
#include "../../../driver/lcd/lcd.h"
#include "../../../driver/HCSR04/HCSR04.h"
#include "../../message.h"
#include "cmsis_os.h"
#include <stdio.h>

extern TIM_HandleTypeDef htim2;

static sr04_t sr04_sensor[DIST_SENSOR_NUM];

static uint16_t last_cm[DIST_SENSOR_NUM] = {DIST_FAR_CM, DIST_FAR_CM, DIST_FAR_CM};   // 가장 최근 값
static volatile uint32_t update_cnt[DIST_SENSOR_NUM];                                 // 측정 횟수

/* 측정 한 번의 결과 저장 (무응답이면 DIST_FAR_CM) */
static void dist_store(dist_sensor_t id, uint16_t cm)
{
	last_cm[id] = cm;
	update_cnt[id]++;
}

/* Echo 핀 변화 -> 해당 센서의 시간 측정 */
void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
	if (GPIO_Pin == GPIO_PIN_10) {
		HCSR04_echoISR(&sr04_sensor[DIST_LEFT]);
	}
	if (GPIO_Pin == GPIO_PIN_5) {
		HCSR04_echoISR(&sr04_sensor[DIST_CENTER]);
	}
	if (GPIO_Pin == GPIO_PIN_3) {
		HCSR04_echoISR(&sr04_sensor[DIST_RIGHT]);
	}
}

void Dist_task_init(void)
{
	HCSR04_init(&sr04_sensor[DIST_LEFT],   &htim2, GPIOA, GPIO_PIN_8,  GPIOB, GPIO_PIN_10);  // 왼쪽
	HCSR04_init(&sr04_sensor[DIST_CENTER], &htim2, GPIOB, GPIO_PIN_4,  GPIOB, GPIO_PIN_5);   // 앞
	HCSR04_init(&sr04_sensor[DIST_RIGHT],  &htim2, GPIOA, GPIO_PIN_10, GPIOB, GPIO_PIN_3);   // 오른쪽
}

void Dist_request(dist_sensor_t id)
{
	/* Echo 핀이 High 로 멈춰 트리거가 안 되면(BUSY) 무응답으로 기록 */
	if (HCSR04_start(&sr04_sensor[id]) == HCSR04_ERR_BUSY) {
		dist_store(id, DIST_FAR_CM);
	}
}

void Dist_task(dist_sensor_t id)
{
	uint32_t distTime = 0;
	hcsr04_status_t st = HCSR04_getResult(&sr04_sensor[id], &distTime);

	if (st == HCSR04_OK) {
		uint16_t cm = (uint16_t)(distTime * 17 / 1000);   // us -> cm (음속 340m/s, 왕복)
		if (cm > DIST_MAX_RANGE_CM) {
			cm = DIST_FAR_CM;                             // 너무 멀면 "멀다"
		}
		dist_store(id, cm);
	}
	else if (st == HCSR04_ERR_NO_ECHO) {
		dist_store(id, DIST_FAR_CM);                      // 무응답 = "멀다"
	}
}

uint16_t Dist_get_last_cm(dist_sensor_t id)
{
	return last_cm[id];
}

uint32_t Dist_get_update_count(dist_sensor_t id)
{
	return update_cnt[id];
}

/* LCD 2번째 줄: "L 10 C 45 R 12" (멀다/무응답은 200) */
void display_distance(void)
{
	char buff[20];

	if (osMutexWait(lcdMutexHandle, osWaitForever) == osOK) {
		snprintf(buff, sizeof(buff), "L%3u C%3u R%3u  ",
				(unsigned)last_cm[DIST_LEFT], (unsigned)last_cm[DIST_CENTER], (unsigned)last_cm[DIST_RIGHT]);
		Lcd_writeStringXY(1, 0, buff);
		osMutexRelease(lcdMutexHandle);
	}
}

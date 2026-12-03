/*
 * Dist_task.h
 *
 *  Created on: 2026. 11. 13.
 *      Author: kccistc
 *
 *  초음파 센서 3개(왼쪽 / 앞 / 오른쪽) 측정
 *   - 센서마다 "가장 최근에 잰 값" 하나와 "측정 횟수"만 제공 (지난 값은 기억하지 않음)
 */

#ifndef SRC_AP_TASK_DIST_TASK_DIST_TASK_H_
#define SRC_AP_TASK_DIST_TASK_DIST_TASK_H_

#include "stm32f4xx_hal.h"
#include <stdint.h>

typedef enum
{
	DIST_LEFT = 0,
	DIST_CENTER,
	DIST_RIGHT,
	DIST_SENSOR_NUM
} dist_sensor_t;

#define DIST_MEAS_DELAY_MS   50    // 센서 1개 트리거 후 결과를 읽기까지 대기 (메아리가 다음 센서에 섞이지 않게)
#define DIST_MAX_RANGE_CM    120   // 이보다 먼 값은 "멀다"로 처리
#define DIST_FAR_CM          200   // "멀다 / 무응답"을 나타내는 값

void     Dist_task_init(void);                       // 센서 3개 핀 설정
void     Dist_request(dist_sensor_t id);             // 측정 시작 (트리거)
void     Dist_task(dist_sensor_t id);                // 측정 결과 읽기 (Dist_request 후 DIST_MEAS_DELAY_MS 뒤)
uint16_t Dist_get_last_cm(dist_sensor_t id);         // 가장 최근 값 cm (무응답/120cm 초과 = DIST_FAR_CM)
uint32_t Dist_get_update_count(dist_sensor_t id);    // 측정 횟수 (성공/무응답 모두 +1) -> 새 값이 들어왔는지 확인용
void     display_distance(void);                     // LCD 2번째 줄에 "L C R" 거리 표시

#endif /* SRC_AP_TASK_DIST_TASK_DIST_TASK_H_ */

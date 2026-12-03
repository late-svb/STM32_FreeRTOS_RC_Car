/*
 * dc_motor.h
 *
 *  Created on: 2026. 11. 11.
 *      Author: kccistc
 *
 *  DC 모터 1개 구동 (TIM PWM 듀티 + 방향 GPIO 2개)
 */

#ifndef SRC_DRIVER_DC_MOTOR_DC_MOTOR_H_
#define SRC_DRIVER_DC_MOTOR_DC_MOTOR_H_

#include "stm32f4xx_hal.h"

typedef struct {
	TIM_HandleTypeDef *htim;   // PWM 타이머
	uint32_t Ch;               // PWM 채널
	GPIO_TypeDef* GPIO1;       // 방향 핀 1
	uint16_t GPIO1_Pin;
	GPIO_TypeDef* GPIO2;       // 방향 핀 2
	uint16_t GPIO2_Pin;
	uint16_t duty_min;         // 속도 1 일 때 듀티 (이보다 낮으면 바퀴가 안 굴러감)
	uint16_t kick_duty;        // 출발 순간 듀티
	uint16_t kick_ms;          // 출발 순간 듀티 유지 시간 (0 = 사용 안 함)
	uint32_t kick_until;       // 출발 순간 듀티 종료 시각 (내부용)
	int8_t   last_sign;        // 직전 방향 1 / -1 / 0 (내부용)
} motor_t;

#define MOTOR_PWM_MAX	999        // TIM3 Period(1000-1) 에 맞춘 최대 듀티

void motor_init(motor_t *motor, TIM_HandleTypeDef *htim, uint32_t Ch,
		GPIO_TypeDef* GPIO1, uint16_t GPIO1_Pin,
		GPIO_TypeDef* GPIO2, uint16_t GPIO2_Pin);
void motor_drive(motor_t *motor, int16_t speed);                           // speed -999~999 (+ 전진, - 후진, 0 정지)
void motor_set_duty_min(motor_t *motor, uint16_t duty_min);                // 속도 1~999 -> 듀티 duty_min~999
void motor_set_kick(motor_t *motor, uint16_t kick_duty, uint16_t kick_ms); // 출발/방향 전환 순간 kick_ms 동안 kick_duty

#endif /* SRC_DRIVER_DC_MOTOR_DC_MOTOR_H_ */

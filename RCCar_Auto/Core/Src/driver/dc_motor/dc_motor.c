/*
 * dc_motor.c
 *
 *  Created on: 2026. 11. 11.
 *      Author: kccistc
 */

#include "dc_motor.h"

void motor_init(motor_t *motor, TIM_HandleTypeDef *htim, uint32_t Ch,
		GPIO_TypeDef* GPIO1, uint16_t GPIO1_Pin,
		GPIO_TypeDef* GPIO2, uint16_t GPIO2_Pin)
{
	motor->htim = htim;
	motor->Ch = Ch;
	motor->GPIO1 = GPIO1;
	motor->GPIO1_Pin = GPIO1_Pin;
	motor->GPIO2 = GPIO2;
	motor->GPIO2_Pin = GPIO2_Pin;
	motor->duty_min = 0;       // 0 이면 속도 값 = 듀티 그대로
	motor->kick_duty = 0;
	motor->kick_ms = 0;
	motor->kick_until = 0;
	motor->last_sign = 0;
}

void motor_set_duty_min(motor_t *motor, uint16_t duty_min)
{
	if (duty_min > MOTOR_PWM_MAX) {
		duty_min = MOTOR_PWM_MAX;
	}
	motor->duty_min = duty_min;
}

void motor_set_kick(motor_t *motor, uint16_t kick_duty, uint16_t kick_ms)
{
	if (kick_duty > MOTOR_PWM_MAX) {
		kick_duty = MOTOR_PWM_MAX;
	}
	motor->kick_duty = kick_duty;
	motor->kick_ms = kick_ms;
}

/* 모터 하나 구동: speed > 0 전진, < 0 후진, 0 정지(관성)
 * 전진 = GPIO1 SET, GPIO2 RESET */
void motor_drive(motor_t *motor, int16_t speed)
{
	if (speed > MOTOR_PWM_MAX) {
		speed = MOTOR_PWM_MAX;
	}
	else if (speed < -MOTOR_PWM_MAX) {
		speed = -MOTOR_PWM_MAX;
	}

	if (speed == 0) {                                  // 정지: PWM 0, 방향 핀 둘 다 LOW
		__HAL_TIM_SET_COMPARE(motor->htim, motor->Ch, 0);
		HAL_GPIO_WritePin(motor->GPIO1, motor->GPIO1_Pin, GPIO_PIN_RESET);
		HAL_GPIO_WritePin(motor->GPIO2, motor->GPIO2_Pin, GPIO_PIN_RESET);
		motor->last_sign = 0;
		return;
	}

	uint8_t forward = (speed > 0) ? 1 : 0;
	uint16_t level = (speed > 0) ? (uint16_t)speed : (uint16_t)(-speed);

	/* 속도 1~999 -> 듀티 duty_min~999 */
	uint16_t duty = level;
	if (motor->duty_min > 0) {
		duty = motor->duty_min
		     + (uint16_t)(((uint32_t)(level - 1) * (MOTOR_PWM_MAX - motor->duty_min)) / (MOTOR_PWM_MAX - 1));
	}

	/* 정지 -> 움직임, 또는 방향이 바뀐 순간에만 kick_ms 동안 kick_duty */
	int8_t sign = (speed > 0) ? 1 : -1;
	uint32_t now = HAL_GetTick();
	if ((motor->kick_ms > 0) && (sign != motor->last_sign)) {
		motor->kick_until = now + motor->kick_ms;
	}
	motor->last_sign = sign;
	if ((motor->kick_ms > 0) && ((int32_t)(motor->kick_until - now) > 0) && (duty < motor->kick_duty)) {
		duty = motor->kick_duty;
	}

	__HAL_TIM_SET_COMPARE(motor->htim, motor->Ch, duty);
	HAL_GPIO_WritePin(motor->GPIO1, motor->GPIO1_Pin, forward ? GPIO_PIN_SET : GPIO_PIN_RESET);
	HAL_GPIO_WritePin(motor->GPIO2, motor->GPIO2_Pin, forward ? GPIO_PIN_RESET : GPIO_PIN_SET);

	HAL_TIM_PWM_Start(motor->htim, motor->Ch);         // 이미 동작 중이면 HAL 이 그냥 넘어감
}

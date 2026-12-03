/*
 * button_task.c
 *
 *  Created on: 2026. 11. 12.
 *      Author: kccistc
 *
 *  버튼 입력 -> btnQue 로 전달 (LCD 는 쓰지 않음)
 *   - PC1 : 시작/정지 (BTN_RUN_STOP)
 *   - PC0 : TEST MODE (BTN_LEFT)
 */

#include "button_task.h"
#include "cmsis_os.h"
#include "../../../driver/button/button.h"
#include "../../message.h" // enum 자료형을 가져다가 사용.

static button_t btn_run_stop, btn_left;

void button_task_init(void)
{
	button_init(&btn_run_stop, GPIOC, GPIO_PIN_1);   // PC1 : 시작/정지
	button_init(&btn_left, GPIOC, GPIO_PIN_0);       // PC0 : TEST MODE
}

void button_task(void)
{
	if (button_getState(&btn_run_stop) == ACT_RELEASE) {
		osMessagePut(btnQueHandle, BTN_RUN_STOP, 10);
	}
	else if (button_getState(&btn_left) == ACT_RELEASE) {
		osMessagePut(btnQueHandle, BTN_LEFT, 10);
	}
}

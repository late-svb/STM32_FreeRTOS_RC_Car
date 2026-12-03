/*
 * message.h
 *
 *  Created on: 2026. 11. 12.
 *      Author: kccistc
 */

#ifndef SRC_AP_MESSAGE_H_
#define SRC_AP_MESSAGE_H_

#include "cmsis_os.h"

typedef enum {BTN_RUN_STOP = 1, BTN_LEFT} btn_status_t;   // 버튼 메시지 (PC1 시작/정지, PC0 TEST)
extern osMessageQId btnQueHandle;

typedef enum {COMM_RUN = 1, COMM_STOP, COMM_SPEED} comm_status_t;   // UART 명령 (RUN* / STOP* / SPD<n>*)

typedef struct {
	comm_status_t status;
	int speed;
} comm_data_t;

extern osMessageQId commQueueHandle;

extern osMutexId lcdMutexHandle;

#endif /* SRC_AP_MESSAGE_H_ */

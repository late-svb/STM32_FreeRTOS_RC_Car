/*
 * delay.h
 *
 *  Created on: 2026. 10. 27.
 *      Author: rhoblack
 */

#ifndef SRC_COMMON_DELAY_H_
#define SRC_COMMON_DELAY_H_

#include "stm32f4xx_hal.h"

void delay_init(void);          // DWT 사이클 카운터 켜기
void delay_us(uint32_t us);     // us 단위 대기 (초음파 트리거 10us 에 사용)

#endif /* SRC_COMMON_DELAY_H_ */

/*
 * sd_card.h
 *
 * 
 *      Author: sunfyre
 */

#ifndef SRC_SD_CARD_H_
#define SRC_SD_CARD_H_

#include "stm32l0xx_hal.h"

uint8_t SD_Init(void);
uint8_t SD_SendCommand(uint8_t cmd,
                       uint32_t arg,
                       uint8_t crc);


#endif /* SRC_SD_CARD_H_ */

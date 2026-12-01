/*
 * sd_card.c
 *
 *  Created on: 30 Nov 2026
 *      Author: sunfyre
 */


#include "sd_card.h"
#include "main.h"

extern void Serial_Print(const char *msg);

extern SPI_HandleTypeDef hspi1;

static uint8_t SD_Transfer(uint8_t data)
{
    uint8_t rx = 0xFF;

    if (HAL_SPI_TransmitReceive(
        &hspi1, &data, &rx, 1, 100) != HAL_OK)
    {
        return 0xFF;
    }

    return rx;
}

static void SD_Select(void)
{
    HAL_GPIO_WritePin(SD_CS_GPIO_Port,
                      SD_CS_Pin,
                      GPIO_PIN_RESET);
}

static void SD_Deselect(void)
{
    HAL_GPIO_WritePin(SD_CS_GPIO_Port,
                      SD_CS_Pin,
                      GPIO_PIN_SET);

    SD_Transfer(0xFF);
}

uint8_t SD_SendCommand(uint8_t cmd,
                       uint32_t arg,
                       uint8_t crc)
{
    uint8_t response = 0xFF;

    SD_Deselect();
    SD_Select();

    SD_Transfer(0x40 | cmd);
    SD_Transfer((uint8_t)(arg >> 24));
    SD_Transfer((uint8_t)(arg >> 16));
    SD_Transfer((uint8_t)(arg >> 8));
    SD_Transfer((uint8_t)arg);
    SD_Transfer(crc);

    for (int i = 0; i < 10; i++)
    {
        response = SD_Transfer(0xFF);

        if ((response & 0x80) == 0)
            break;
    }

    return response;
}

uint8_t SD_Init(void)
{
    uint8_t response;
    uint8_t r7[4];
    uint8_t ocr[4];

    HAL_Delay(100);

    SD_Deselect();

    // Send at least 80 clock pulses
    for (int i = 0; i < 10; i++)
    {
        SD_Transfer(0xFF);
    }

    // CMD0: Enter SPI idle state
    response = SD_SendCommand(0, 0, 0x95);
    SD_Deselect();

    if (response != 0x01)
        return 1;

    // CMD8: Check voltage and card version
    response = SD_SendCommand(8, 0x1AA, 0x87);

    if (response != 0x01)
    {
        SD_Deselect();
        return 2;
    }

    for (int i = 0; i < 4; i++)
    {
        r7[i] = SD_Transfer(0xFF);
    }

    SD_Deselect();

    if (r7[2] != 0x01 || r7[3] != 0xAA)
        return 3;

    // CMD55 + ACMD41: Initialize card
    uint32_t start = HAL_GetTick();

    do
    {
        response = SD_SendCommand(55, 0, 0x01);
        SD_Deselect();

        if (response > 0x01)
            return 4;

        response = SD_SendCommand(
            41, 0x40000000, 0x01);

        SD_Deselect();

        if (HAL_GetTick() - start > 2000)
            return 5;

        HAL_Delay(10);

    } while (response != 0x00);

    // CMD58: Read OCR register
    response = SD_SendCommand(58, 0, 0x01);

    if (response != 0x00)
    {
        SD_Deselect();
        return 6;
    }

    for (int i = 0; i < 4; i++)
    {
        ocr[i] = SD_Transfer(0xFF);
    }

    SD_Deselect();

    // Check power-up status
    if (!(ocr[0] & 0x80))
        return 7;

    // Require SDHC/SDXC block addressing
    if (!(ocr[0] & 0x40))
        return 8;

    return 0;
}
uint8_t SD_ReadSector(uint32_t sector,
                      uint8_t *buffer)
{
    uint8_t response;
    uint8_t token;
    uint32_t start;

    Serial_Print("[DEBUG] Sending CMD17\r\n");

    response = SD_SendCommand(17, sector, 0x01);

    Serial_Print("[DEBUG] CMD17 response received\r\n");

    if (response != 0x00)
    {
        Serial_Print("[DEBUG] CMD17 rejected\r\n");
        SD_Deselect();
        return 1;
    }

    Serial_Print("[DEBUG] Waiting for data token\r\n");

    start = HAL_GetTick();

    do
    {
        token = SD_Transfer(0xFF);

        if (HAL_GetTick() - start > 500)
        {
            Serial_Print("[DEBUG] Token timeout\r\n");
            SD_Deselect();
            return 2;
        }

    } while (token == 0xFF);

    if (token != 0xFE)
    {
        Serial_Print("[DEBUG] Invalid token\r\n");
        SD_Deselect();
        return 3;
    }

    Serial_Print("[DEBUG] Data token received\r\n");
    Serial_Print("[DEBUG] Reading 512 bytes\r\n");

    for (uint16_t i = 0; i < 512; i++)
    {
        buffer[i] = SD_Transfer(0xFF);

        if ((i + 1) % 128 == 0)
        {
            Serial_Print("[DEBUG] 128-byte chunk read\r\n");
        }
    }

    Serial_Print("[DEBUG] Reading CRC\r\n");

    SD_Transfer(0xFF);
    SD_Transfer(0xFF);

    SD_Deselect();

    Serial_Print("[DEBUG] Read complete\r\n");

    return 0;
}
uint8_t SD_WriteSector(uint32_t sector,
                       const uint8_t *buffer)
{
    uint8_t response;
    uint32_t start;

    // CMD24: Write single block
    response = SD_SendCommand(24, sector, 0x01);

    if (response != 0x00)
    {
        SD_Deselect();
        return 1;
    }

    // Wait until SD card is ready
    start = HAL_GetTick();

    while (SD_Transfer(0xFF) != 0xFF)
    {
        if (HAL_GetTick() - start > 500)
        {
            SD_Deselect();
            return 2;
        }
    }

    // Send data start token
    SD_Transfer(0xFE);

    // Write 512 bytes
    for (uint16_t i = 0; i < SD_SECTOR_SIZE; i++)
    {
        SD_Transfer(buffer[i]);
    }

    // Send dummy CRC bytes
    SD_Transfer(0xFF);
    SD_Transfer(0xFF);

    // Check data response
    response = SD_Transfer(0xFF);

    if ((response & 0x1F) != 0x05)
    {
        SD_Deselect();
        return 3;
    }

    // Wait for internal flash programming
    start = HAL_GetTick();

    while (SD_Transfer(0xFF) != 0xFF)
    {
        if (HAL_GetTick() - start > 2000)
        {
            SD_Deselect();
            return 4;
        }
    }

    SD_Deselect();

    return 0;
}

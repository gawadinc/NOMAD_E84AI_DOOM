/*******************************************************************************
 * File Name:   doomgeneric_psoc.c
 * Description: Platform abstraction layer for doomgeneric on Infineon PSOC Edge E84
 *              (FreeRTOS + GFXSS MIPI-DSI BGR565 framebuffer).
 *******************************************************************************/

#include "doomgeneric.h"
#include "doomkeys.h"

#include "FreeRTOS.h"
#include "task.h"

#include "cy_graphics.h"
#include "gfx_task.h"
#include "vg_lite.h"

#include <stdint.h>
#include <string.h>
#include <stdio.h>

/*******************************************************************************
 * External Graphics References (из твоего gfx_task.c)
 * Убедись, что эти переменные/функции не static, либо сделай для них геттеры.
 *******************************************************************************/
extern GFXSS_Type *base;
extern cy_stc_gfx_context_t gfx_context;
extern vg_lite_buffer_t *g_doom_fb; // Указатель на твой единственный buffer0

/*******************************************************************************
 * Color Conversion Helper
 *******************************************************************************/
static inline uint16_t rgb888_to_bgr565(uint32_t c)
{
    uint16_t r = (uint16_t)((c >> 16) & 0xFFU);
    uint16_t g = (uint16_t)((c >> 8)  & 0xFFU);
    uint16_t b = (uint16_t)( c        & 0xFFU);

    // Формат BGR565: [B:5][G:6][R:5]
    return (uint16_t)(((b >> 3) << 11) | ((g >> 2) << 5) | (r >> 3));
}

/*******************************************************************************
 * doomgeneric Platform API
 *******************************************************************************/

/**
 * Инициализация платформы.
 * Поскольку дисплей и GFXSS уже подняты в cm55_ns_gfx_task(),
 * здесь просто чистим фреймбуфер чёрным цветом (при желании).
 */
void DG_Init(void)
{
    if (g_doom_fb != NULL && g_doom_fb->memory != NULL)
    {
        memset(g_doom_fb->memory, 0, (size_t)g_doom_fb->stride * g_doom_fb->height);
        SCB_CleanDCache_by_Addr((uint32_t *)g_doom_fb->memory,
                                (int32_t)(g_doom_fb->stride * g_doom_fb->height));
        Cy_GFXSS_Set_FrameBuffer(base, (uint32_t *)g_doom_fb->address, &gfx_context);
    }
}

/**
 * Вывод готового кадра из DG_ScreenBuffer (0x00RRGGBB) в BGR565-фреймбуфер.
 */
void DG_DrawFrame(void)
{
	
static uint32_t fc = 0;
    if ((fc++ % 30) == 0)
        printf("DG_DrawFrame #%lu\r\n", (unsigned long)fc);
	
    if (g_doom_fb == NULL || g_doom_fb->memory == NULL || DG_ScreenBuffer == NULL)
    {
        return;
    }

    uint16_t *dst = (uint16_t *)g_doom_fb->memory;
    int stride_px = (int)(g_doom_fb->stride / sizeof(uint16_t));
    int fb_w      = (int)g_doom_fb->width;
    int fb_h      = (int)g_doom_fb->height;

    // Расчёт смещения для центрирования кадра DOOM на дисплее
    int x_off = (fb_w > DOOMGENERIC_RESX) ? ((fb_w - DOOMGENERIC_RESX) / 2) : 0;
    int y_off = (fb_h > DOOMGENERIC_RESY) ? ((fb_h - DOOMGENERIC_RESY) / 2) : 0;

    int copy_w = (DOOMGENERIC_RESX < fb_w) ? DOOMGENERIC_RESX : fb_w;
    int copy_h = (DOOMGENERIC_RESY < fb_h) ? DOOMGENERIC_RESY : fb_h;

    for (int y = 0; y < copy_h; y++)
    {
        const uint32_t *src_row = &DG_ScreenBuffer[y * DOOMGENERIC_RESX];
        uint16_t *dst_row       = &dst[(y + y_off) * stride_px + x_off];

        for (int x = 0; x < copy_w; x++)
        {
            dst_row[x] = rgb888_to_bgr565(src_row[x]);
        }
    }

    // Обязательный сброс D-Cache ядра Cortex-M55, чтобы Display Controller увидел кадр
    SCB_CleanDCache_by_Addr((uint32_t *)dst, (int32_t)(g_doom_fb->stride * g_doom_fb->height));
}

/**
 * Сон в миллисекундах через FreeRTOS.
 */
void DG_SleepMs(uint32_t ms)
{
    vTaskDelay(pdMS_TO_TICKS(ms));
}

/**
 * Время в миллисекундах с момента старта системы.
 */
uint32_t DG_GetTicksMs(void)
{
    return (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
}

/**
 * Опрос ввода. Пока заглушка — возвращает 0 (нет событий).
 * Сюда потом удобно прикрутить UART, кнопки или тачскрин по I2C.
 */
int DG_GetKey(int *pressed, unsigned char *doomKey)
{
    (void)pressed;
    (void)doomKey;
    return 0;
}

/**
 * Заголовок окна (на bare-metal / дисплее без ОС не нужен).
 */
void DG_SetWindowTitle(const char *title)
{
    (void)title;
}

int mkdir(const char *path, unsigned int mode)
{
    (void)path;
    (void)mode;
    return -1;
}
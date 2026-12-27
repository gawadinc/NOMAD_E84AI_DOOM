/*******************************************************************************
 * File Name:   gfx_task.c
 * Description: Graphics task for PSOC Edge E84 running doomgeneric in
 *              single-buffered BGR565 mode via GFXSS / MIPI-DSI.
 *******************************************************************************/

/*******************************************************************************
 * Header Files
 *******************************************************************************/
#include "retarget_io_init.h"

#include "cy_graphics.h"

#include "FreeRTOS.h"
#include "task.h"

#include "vg_lite.h"
#include "vg_lite_platform.h"
#include "gfx_task.h"

#include "doomgeneric.h"

/*******************************************************************************
 * Macros
 *******************************************************************************/
#define VG_PARAMS_POS                       (0UL)

#if defined(USE_KIT_PSE84_AI)
#define I2C_CONTROLLER_IRQ_PRIORITY         (2UL)
#define DISPLAY_I2C_CONTROLLER_IRQ          (CYBSP_I2C_DISPLAY_CONTROLLER_IRQ)
#define DISPLAY_I2C_CONTROLLER_HW           (CYBSP_I2C_DISPLAY_CONTROLLER_HW)
#define DISPLAY_I2C_CONTROLLER_config       (CYBSP_I2C_DISPLAY_CONTROLLER_config)
#elif !defined(USE_KIT_PSE84_HMI)
#define I2C_CONTROLLER_IRQ_PRIORITY         (2UL)
#define DISPLAY_I2C_CONTROLLER_IRQ          (CYBSP_I2C_CONTROLLER_IRQ)
#define DISPLAY_I2C_CONTROLLER_HW           (CYBSP_I2C_CONTROLLER_HW)
#define DISPLAY_I2C_CONTROLLER_config       (CYBSP_I2C_CONTROLLER_config)
#endif

/*******************************************************************************
 * Global Variable(s)
 *******************************************************************************/
/* Не static — используются в doomgeneric_psoc.c через extern */
GFXSS_Type *base = (GFXSS_Type *)GFXSS;
cy_stc_gfx_context_t gfx_context;
vg_lite_buffer_t *g_doom_fb = NULL;

static vg_lite_buffer_t buffer0;

/* Heap memory for VGLite to allocate memory for the frame buffer */
CY_SECTION(".cy_gpu_buf") uint8_t contiguous_mem[VGLITE_HEAP_SIZE];

volatile void *vglite_heap_base = &contiguous_mem;

cy_stc_sysint_t dc_irq_cfg =
{
    .intrSrc      = gfxss_interrupt_dc_IRQn,
    .intrPriority = DC_INT_PRIORITY
};

#if defined(USE_KIT_PSE84_HMI)
mtb_display_st7701s_backlight_config_t st7701s_backlight_cfg =
{
    .bl_port    = CYBSP_DISP_BACKLIGHT_PWM_PORT,
    .bl_pin     = CYBSP_DISP_BACKLIGHT_PWM_PIN,
    .pwm_hw     = CYBSP_PWM_DISP_BACKLIGHT_HW,
    .pwm_num    = CYBSP_PWM_DISP_BACKLIGHT_NUM,
    .pwm_config = &CYBSP_PWM_DISP_BACKLIGHT_config
};
#else
cy_stc_scb_i2c_context_t disp_i2c_controller_context;

cy_stc_sysint_t disp_i2c_controller_irq_cfg =
{
    .intrSrc      = DISPLAY_I2C_CONTROLLER_IRQ,
    .intrPriority = I2C_CONTROLLER_IRQ_PRIORITY,
};
#endif

static __IO int32_t active_buffer  = RESET_VAL;
static __IO int32_t pending_buffer = INVALID_VAL;

/*******************************************************************************
 * Function Name: dc_irq_handler
 ********************************************************************************
 * Summary:
 *  Display Controller interrupt handler invoked when DC finishes utilizing
 *  the current frame buffer.
 *******************************************************************************/
static void dc_irq_handler(void)
{
    if (pending_buffer >= RESET_VAL)
    {
        active_buffer  = pending_buffer;
        pending_buffer = INVALID_VAL;
    }

    /* Clear the DC interrupt */
    Cy_GFXSS_Clear_DC_Interrupt(base, &gfx_context);
}

#if !defined(USE_KIT_PSE84_HMI)
/*******************************************************************************
 * Function Name: disp_i2c_controller_interrupt
 ********************************************************************************
 * Summary:
 *  I2C controller ISR invoking Cy_SCB_I2C_Interrupt for display init.
 *******************************************************************************/
static void disp_i2c_controller_interrupt(void)
{
    Cy_SCB_I2C_Interrupt(DISPLAY_I2C_CONTROLLER_HW, &disp_i2c_controller_context);
}
#endif

/*******************************************************************************
 * Function Name: cm55_ns_gfx_task
 ********************************************************************************
 * Summary:
 *   FreeRTOS task callback:
 *     - Initializes GFX subsystem and MIPI-DSI panel.
 *     - Allocates a single BGR565 framebuffer (buffer0).
 *     - Starts doomgeneric main loop.
 *******************************************************************************/
void cm55_ns_gfx_task(void *arg)
{
    CY_UNUSED_PARAMETER(arg);

    cy_en_gfx_status_t status         = CY_GFX_SUCCESS;
    vg_lite_error_t error             = VG_LITE_SUCCESS;
    cy_en_sysint_status_t sysint_status = CY_SYSINT_SUCCESS;
    cy_rslt_t panel_status            = CY_RSLT_SUCCESS;

#if !defined(USE_KIT_PSE84_HMI)
    cy_en_scb_i2c_status_t i2c_result = CY_SCB_I2C_SUCCESS;

    /* MIPI-DSI Display specific configs */
    GFXSS_config.mipi_dsi_cfg = &mtb_disp_waveshare_4p3_dsi_config;
#endif

    /* Initializes the graphics system according to the configuration */
    status = Cy_GFXSS_Init(base, &GFXSS_config, &gfx_context);
    if (CY_GFX_SUCCESS != status)
    {
        printf("Graphics subsystem initialization failed: %d\r\n", status);
        handle_app_error();
    }

    /* Initialize GFXSS DC interrupt */
    sysint_status = Cy_SysInt_Init(&dc_irq_cfg, dc_irq_handler);
    if (CY_SYSINT_SUCCESS != sysint_status)
    {
        printf("Error in registering DC interrupt: %d\r\n", sysint_status);
        handle_app_error();
    }

    /* Enable interrupt in NVIC */
    NVIC_EnableIRQ(GFXSS_DC_IRQ);

#if defined(USE_KIT_PSE84_HMI)
    panel_status = mtb_display_st7701s_init(GFXSS_GFXSS_MIPIDSI, &st7701s_backlight_cfg);
    if (CY_MIPIDSI_SUCCESS != panel_status)
    {
        printf("st7701s 4-inch display init failed with status = %u\r\n", (unsigned int)panel_status);
        CY_ASSERT(0);
    }
    mtb_display_st7701s_set_brightness(BRIGHTNESS_PERCENTAGE);
#else
    /* Initialize the I2C in controller mode */
    i2c_result = Cy_SCB_I2C_Init(DISPLAY_I2C_CONTROLLER_HW,
                                 &DISPLAY_I2C_CONTROLLER_config,
                                 &disp_i2c_controller_context);
    if (CY_SCB_I2C_SUCCESS != i2c_result)
    {
        printf("I2C controller initialization failed!\r\n");
        handle_app_error();
    }

    /* Initialize the I2C interrupt */
    sysint_status = Cy_SysInt_Init(&disp_i2c_controller_irq_cfg,
                                   &disp_i2c_controller_interrupt);
    if (CY_SYSINT_SUCCESS != sysint_status)
    {
        printf("I2C controller interrupt initialization failed!\r\n");
        handle_app_error();
    }

    /* Enable the I2C interrupts */
    NVIC_EnableIRQ(disp_i2c_controller_irq_cfg.intrSrc);

    /* Enable the I2C */
    Cy_SCB_I2C_Enable(DISPLAY_I2C_CONTROLLER_HW);

    /* Allow I2C to stabilize before initializing the display */
    Cy_SysLib_Delay(200);

    /* Initialize the display */
    panel_status = mtb_disp_waveshare_4p3_init(DISPLAY_I2C_CONTROLLER_HW,
                                               &disp_i2c_controller_context);
    if (CY_RSLT_SUCCESS != panel_status)
    {
        printf("Waveshare 4.3-inch R-Pi display init failed with status = %u\r\n", (unsigned int)panel_status);
        handle_app_error();
    }
#endif

    /* Allocate memory for VGLite from the vglite_heap_base */
    vg_module_parameters_t vg_params;
    vg_params.register_mem_base                  = (uint32_t)GFXSS_GFXSS_GPU_GCNANO;
    vg_params.gpu_mem_base[VG_PARAMS_POS]        = GPU_MEM_BASE;
    vg_params.contiguous_mem_base[VG_PARAMS_POS] = (volatile void *)vglite_heap_base;
    vg_params.contiguous_mem_size[VG_PARAMS_POS] = VGLITE_HEAP_SIZE;

    /* Initialize VGLite memory */
    vg_lite_init_mem(&vg_params);

    /* Initialize the VGLite context */
    error = vg_lite_init(DISPLAY_W, DISPLAY_H);
    if (VG_LITE_SUCCESS != error)
    {
        printf("vg_lite engine init failed: %d\r\n", error);
        handle_app_error();
    }

    /* Allocate the single frame buffer (buffer0) */
    buffer0.width  = DISPLAY_W;
    buffer0.height = DISPLAY_H;
    buffer0.format = VG_LITE_BGR565;

    error = vg_lite_allocate(&buffer0);
    if (error)
    {
        printf("Buffer0 allocation failed: vg_lite_allocate() returned error %d\r\n", error);
        handle_app_error();
    }

    /* Expose framebuffer pointer to doomgeneric_psoc.c */
    g_doom_fb = &buffer0;

    /* Display buffer0 once before starting DOOM */
    pending_buffer = active_buffer;
    Cy_GFXSS_Set_FrameBuffer(base, (uint32_t *)(buffer0.address), &gfx_context);

    printf("Starting doomgeneric...\r\n");

    static char *doom_argv[] = { "doomgeneric", "-iwad", "doom1.wad" };
    doomgeneric_Create(3, doom_argv);

printf("doomgeneric_Create DONE!\r\n");

    while (true)
    {
        doomgeneric_Tick();
    }
}

/* [] END OF FILE */
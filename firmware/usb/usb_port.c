#include "keyboard.h"

#include "control/movement.h"
#include "usbd_core.h"

enum {
    CONTROL_OUT_PMA = 0x40,
    CONTROL_IN_PMA = 0x80,
    KEYBOARD_IN_PMA = 0xc0,
    CONFIG_IN_PMA = 0xc8,
};

static PCD_HandleTypeDef pcd;

static USBD_StatusTypeDef status(HAL_StatusTypeDef result)
{
    return result == HAL_OK ? USBD_OK : result == HAL_BUSY ? USBD_BUSY : USBD_FAIL;
}

void USB_LP_CAN1_RX0_IRQHandler(void)
{
    HAL_PCD_IRQHandler(&pcd);
}

void HAL_PCD_SetupStageCallback(PCD_HandleTypeDef *handle)
{
    USBD_LL_SetupStage(handle->pData, (uint8_t *)handle->Setup);
}

void HAL_PCD_DataOutStageCallback(PCD_HandleTypeDef *handle, uint8_t ep)
{
    USBD_LL_DataOutStage(handle->pData, ep, handle->OUT_ep[ep].xfer_buff);
}

void HAL_PCD_DataInStageCallback(PCD_HandleTypeDef *handle, uint8_t ep)
{
    USBD_LL_DataInStage(handle->pData, ep, handle->IN_ep[ep].xfer_buff);
}

void HAL_PCD_ResetCallback(PCD_HandleTypeDef *handle)
{
    keyboard_invalidate();
    USBD_HandleTypeDef *usb = handle->pData;
    USBD_LL_SetSpeed(usb, USBD_SPEED_FULL);
    USBD_LL_Reset(usb);
}

void HAL_PCD_SuspendCallback(PCD_HandleTypeDef *handle)
{
    USBD_HandleTypeDef *usb = handle->pData;
    if (usb->dev_state == USBD_STATE_SUSPENDED) {
        return;
    }
    /* The bus is idle. Replace any pending IN payload before it can be polled again. */
    uint8_t released[FOOT_KEYBOARD_REPORT_BYTES] = { 0 };
    USB_WritePMA(handle->Instance, released, KEYBOARD_IN_PMA, sizeof(released));
    keyboard_invalidate();
    USBD_LL_Suspend(usb);
}

void HAL_PCD_ResumeCallback(PCD_HandleTypeDef *handle)
{
    USBD_HandleTypeDef *usb = handle->pData;
    if (usb->dev_state == USBD_STATE_SUSPENDED) {
        USBD_LL_Resume(usb);
    }
}

void HAL_PCD_DisconnectCallback(PCD_HandleTypeDef *handle)
{
    USBD_LL_DevDisconnected(handle->pData);
}

USBD_StatusTypeDef USBD_LL_Init(USBD_HandleTypeDef *usb)
{
    _Static_assert(FOOT_SYSCLK_HZ * 2U / 3U == FOOT_USB_CLK_HZ, "Update USB divider");
    __HAL_RCC_GPIOA_CLK_ENABLE();
    GPIO_InitTypeDef pin = {
        .Pin = GPIO_PIN_12,
        .Mode = GPIO_MODE_OUTPUT_OD,
        .Speed = GPIO_SPEED_FREQ_LOW,
    };
    /* Blue Pill has a fixed D+ pull-up. Signal detach before re-enumerating. */
    HAL_GPIO_WritePin(GPIOA, GPIO_PIN_12, GPIO_PIN_RESET);
    HAL_GPIO_Init(GPIOA, &pin);
    HAL_Delay(FOOT_USB_RECONNECT_MS);

    __HAL_RCC_USB_CONFIG(RCC_USBCLKSOURCE_PLL_DIV1_5);
    __HAL_RCC_USB_CLK_ENABLE();
    pcd.Instance = USB;
    pcd.Init.dev_endpoints = 8;
    pcd.Init.phy_itface = PCD_PHY_EMBEDDED;
    pcd.Init.speed = PCD_SPEED_FULL;
    pcd.pData = usb;
    usb->pData = &pcd;

    if (HAL_PCD_Init(&pcd) != HAL_OK ||
        HAL_PCDEx_PMAConfig(&pcd, 0x00, PCD_SNG_BUF, CONTROL_OUT_PMA) != HAL_OK ||
        HAL_PCDEx_PMAConfig(&pcd, 0x80, PCD_SNG_BUF, CONTROL_IN_PMA) != HAL_OK ||
        HAL_PCDEx_PMAConfig(&pcd, 0x81, PCD_SNG_BUF, KEYBOARD_IN_PMA) != HAL_OK ||
        HAL_PCDEx_PMAConfig(&pcd, 0x82, PCD_SNG_BUF, CONFIG_IN_PMA) != HAL_OK) {
        return USBD_FAIL;
    }
    HAL_NVIC_SetPriority(USB_LP_CAN1_RX0_IRQn, 2, 0);
    HAL_NVIC_EnableIRQ(USB_LP_CAN1_RX0_IRQn);
    return USBD_OK;
}

USBD_StatusTypeDef USBD_LL_Start(USBD_HandleTypeDef *usb)
{
    HAL_StatusTypeDef result = HAL_PCD_Start(usb->pData);
    if (result == HAL_OK) {
        HAL_GPIO_DeInit(GPIOA, GPIO_PIN_12);
    }
    return status(result);
}

USBD_StatusTypeDef USBD_LL_Stop(USBD_HandleTypeDef *usb)
{
    return status(HAL_PCD_Stop(usb->pData));
}

USBD_StatusTypeDef USBD_LL_DeInit(USBD_HandleTypeDef *usb)
{
    HAL_NVIC_DisableIRQ(USB_LP_CAN1_RX0_IRQn);
    HAL_StatusTypeDef result = HAL_PCD_DeInit(usb->pData);
    __HAL_RCC_USB_CLK_DISABLE();
    return status(result);
}

USBD_StatusTypeDef USBD_LL_OpenEP(USBD_HandleTypeDef *usb, uint8_t ep,
                                  uint8_t type, uint16_t max_packet)
{
    return status(HAL_PCD_EP_Open(usb->pData, ep, max_packet, type));
}

USBD_StatusTypeDef USBD_LL_CloseEP(USBD_HandleTypeDef *usb, uint8_t ep)
{
    return status(HAL_PCD_EP_Close(usb->pData, ep));
}

USBD_StatusTypeDef USBD_LL_FlushEP(USBD_HandleTypeDef *usb, uint8_t ep)
{
    return status(HAL_PCD_EP_Flush(usb->pData, ep));
}

USBD_StatusTypeDef USBD_LL_StallEP(USBD_HandleTypeDef *usb, uint8_t ep)
{
    return status(HAL_PCD_EP_SetStall(usb->pData, ep));
}

USBD_StatusTypeDef USBD_LL_ClearStallEP(USBD_HandleTypeDef *usb, uint8_t ep)
{
    return status(HAL_PCD_EP_ClrStall(usb->pData, ep));
}

uint8_t USBD_LL_IsStallEP(USBD_HandleTypeDef *usb, uint8_t ep)
{
    PCD_HandleTypeDef *handle = usb->pData;
    uint8_t index = ep & 0x7f;
    return (ep & 0x80) ? handle->IN_ep[index].is_stall : handle->OUT_ep[index].is_stall;
}

USBD_StatusTypeDef USBD_LL_SetUSBAddress(USBD_HandleTypeDef *usb, uint8_t address)
{
    return status(HAL_PCD_SetAddress(usb->pData, address));
}

USBD_StatusTypeDef USBD_LL_Transmit(USBD_HandleTypeDef *usb, uint8_t ep, uint8_t *buffer,
                                    uint16_t length)
{
    return status(HAL_PCD_EP_Transmit(usb->pData, ep, buffer, length));
}

USBD_StatusTypeDef USBD_LL_PrepareReceive(USBD_HandleTypeDef *usb, uint8_t ep,
                                          uint8_t *buffer, uint16_t length)
{
    return status(HAL_PCD_EP_Receive(usb->pData, ep, buffer, length));
}

uint32_t USBD_LL_GetRxDataSize(USBD_HandleTypeDef *usb, uint8_t ep)
{
    return HAL_PCD_EP_GetRxCount(usb->pData, ep);
}

void USBD_LL_Delay(uint32_t ms)
{
    HAL_Delay(ms);
}

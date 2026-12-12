cmake_minimum_required(VERSION 3.22)
project(foot_controller LANGUAGES C ASM)

set(CUBE "${CMAKE_CURRENT_SOURCE_DIR}/../.deps/STM32CubeF1" CACHE PATH "STM32CubeF1 checkout")
set(HAL "${CUBE}/Drivers/STM32F1xx_HAL_Driver")
set(CMSIS "${CUBE}/Drivers/CMSIS")
set(DEVICE "${CMSIS}/Device/ST/STM32F1xx")
set(USB "${CUBE}/Middlewares/ST/STM32_USB_Device_Library/Core")
if(NOT EXISTS "${HAL}/Src/stm32f1xx_hal.c" OR NOT EXISTS "${DEVICE}/Include/stm32f1xx.h"
   OR NOT EXISTS "${USB}/Src/usbd_core.c")
    message(FATAL_ERROR "Install STM32CubeF1 and its HAL, device CMSIS and USB submodules. See README.md.")
endif()

add_executable(foot-controller.elf
    main.c
    attitude/attitude.c
    bsp/board.c
    config/config_store.c
    config/profile.c
    control/movement.c
    drivers/mpu6050.c
    usb/keyboard.c
    usb/usb_port.c
    "${DEVICE}/Source/Templates/gcc/startup_stm32f103xb.s"
    "${DEVICE}/Source/Templates/system_stm32f1xx.c"
    "${HAL}/Src/stm32f1xx_hal.c"
    "${HAL}/Src/stm32f1xx_hal_cortex.c"
    "${HAL}/Src/stm32f1xx_hal_gpio.c"
    "${HAL}/Src/stm32f1xx_hal_flash.c"
    "${HAL}/Src/stm32f1xx_hal_flash_ex.c"
    "${HAL}/Src/stm32f1xx_hal_i2c.c"
    "${HAL}/Src/stm32f1xx_hal_iwdg.c"
    "${HAL}/Src/stm32f1xx_hal_pcd.c"
    "${HAL}/Src/stm32f1xx_hal_pcd_ex.c"
    "${HAL}/Src/stm32f1xx_hal_rcc.c"
    "${HAL}/Src/stm32f1xx_hal_rcc_ex.c"
    "${HAL}/Src/stm32f1xx_ll_usb.c"
    "${USB}/Src/usbd_core.c"
    "${USB}/Src/usbd_ctlreq.c"
    "${USB}/Src/usbd_ioreq.c"
)
target_compile_features(foot-controller.elf PRIVATE c_std_11)
target_compile_definitions(foot-controller.elf PRIVATE STM32F103xB USE_HAL_DRIVER)
target_include_directories(foot-controller.elf PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/config"
    "${CMAKE_CURRENT_SOURCE_DIR}/../shared"
)
target_include_directories(foot-controller.elf SYSTEM PRIVATE
    "${HAL}/Inc" "${CMSIS}/Include" "${DEVICE}/Include" "${USB}/Inc"
)
target_compile_options(foot-controller.elf PRIVATE
    -mcpu=cortex-m3 -mthumb -ffunction-sections -fdata-sections
    $<$<COMPILE_LANGUAGE:C>:-Wall;-Wextra>
)
set(LINKER_SCRIPT "${CMAKE_CURRENT_SOURCE_DIR}/bsp/stm32f103c8.ld")
set_target_properties(foot-controller.elf PROPERTIES LINK_DEPENDS "${LINKER_SCRIPT}")
target_link_options(foot-controller.elf PRIVATE
    -mcpu=cortex-m3 -mthumb -nostartfiles --specs=nano.specs --specs=nosys.specs
    "-T${LINKER_SCRIPT}"
    -Wl,--gc-sections,--print-memory-usage,-Map=foot-controller.map
)
target_link_libraries(foot-controller.elf PRIVATE m)

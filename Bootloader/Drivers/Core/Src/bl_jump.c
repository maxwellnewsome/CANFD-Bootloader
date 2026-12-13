#include "main.h"
#include "bl_jump.h"
#include "flash_layout.h"



void JumpToApplication(void){
    uint32_t appStack = *(volatile uint32_t *)(APP_START_ADDR);
    uint32_t appResetHandler = *(volatile uint32_t *)(APP_START_ADDR + 4);
    void (*appEntry)(void) = (void (*)(void))appResetHandler;
    __disable_irq();
    SysTick->CTRL = 0; //turn of timer and its interrupt
    SysTick->LOAD = 0; //nothing to count down from, therefore no ticks
    SysTick->VAL = 0; //set counter to 0 and the reached 0 flag to 0

    __set_MSP(appStack); //app's initial stack pointer (word 0 of vector table)

    SCB->VTOR = APP_START_ADDR;
    __DSB(); //Data Synchronization Barrier - Waits for all previous writes to finish
    __ISB(); //Instruction Synchronization Barrier - Flushes cpu pipeline, insutrctions fetched that may hold old vector table
    
    __enable_irq();
    appEntry(); //run the code at the address stored at the reset handler address (word 1 of vector table)
}
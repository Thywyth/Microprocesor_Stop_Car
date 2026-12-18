/*******************************************************************************
* File Name: Timer_us_PM.c
* Version 2.10
*
* Description:
*  This file contains the setup, control, and status commands to support
*  the component operations in the low power mode.
*
* Note:
*  None
*
********************************************************************************
* Copyright 2013-2015, Cypress Semiconductor Corporation.  All rights reserved.
* You may use this file only in accordance with the license, terms, conditions,
* disclaimers, and limitations in the end user license agreement accompanying
* the software package with which this file was provided.
*******************************************************************************/

#include "Timer_us.h"

static Timer_us_BACKUP_STRUCT Timer_us_backup;


/*******************************************************************************
* Function Name: Timer_us_SaveConfig
********************************************************************************
*
* Summary:
*  All configuration registers are retention. Nothing to save here.
*
* Parameters:
*  None
*
* Return:
*  None
*
*******************************************************************************/
void Timer_us_SaveConfig(void)
{

}


/*******************************************************************************
* Function Name: Timer_us_Sleep
********************************************************************************
*
* Summary:
*  Stops the component operation and saves the user configuration.
*
* Parameters:
*  None
*
* Return:
*  None
*
*******************************************************************************/
void Timer_us_Sleep(void)
{
    if(0u != (Timer_us_BLOCK_CONTROL_REG & Timer_us_MASK))
    {
        Timer_us_backup.enableState = 1u;
    }
    else
    {
        Timer_us_backup.enableState = 0u;
    }

    Timer_us_Stop();
    Timer_us_SaveConfig();
}


/*******************************************************************************
* Function Name: Timer_us_RestoreConfig
********************************************************************************
*
* Summary:
*  All configuration registers are retention. Nothing to restore here.
*
* Parameters:
*  None
*
* Return:
*  None
*
*******************************************************************************/
void Timer_us_RestoreConfig(void)
{

}


/*******************************************************************************
* Function Name: Timer_us_Wakeup
********************************************************************************
*
* Summary:
*  Restores the user configuration and restores the enable state.
*
* Parameters:
*  None
*
* Return:
*  None
*
*******************************************************************************/
void Timer_us_Wakeup(void)
{
    Timer_us_RestoreConfig();

    if(0u != Timer_us_backup.enableState)
    {
        Timer_us_Enable();
    }
}


/* [] END OF FILE */

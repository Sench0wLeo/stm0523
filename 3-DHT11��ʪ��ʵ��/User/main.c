#include "system.h"
#include "SysTick.h"
#include "led.h"
#include "usart.h"
#include "tftlcd.h"
#include "dht11.h"
#include <stdio.h>
#include <string.h>

static u8 g_temp = 0;
static u8 g_humi = 0;
static u8 g_dht_ready = 0;
static u8 g_led1_on = 0;
static u8 g_led2_on = 0;
static char g_last_cmd[32] = "WAITING";
static u8 g_dht_warmup = 1;

static void CopyLastCommand(const char *cmd)
{
	u8 i = 0;

	while ((cmd[i] != '\0') && (i < (sizeof(g_last_cmd) - 1)))
	{
		g_last_cmd[i] = cmd[i];
		i++;
	}
	g_last_cmd[i] = '\0';
}

static void LED_SetState(u8 index, u8 is_on)
{
	if (index == 1)
	{
		LED1 = is_on ? 0 : 1;
		g_led1_on = is_on;
	}
	else if (index == 2)
	{
		LED2 = is_on ? 0 : 1;
		g_led2_on = is_on;
	}
}

static void LCD_DrawStaticUI(void)
{
	LCD_Clear(WHITE);
}

static void LCD_UpdateRuntimeUI(void)
{
	char line[40];

	FRONT_COLOR = BLUE;
	sprintf(line, "Temp: %2d C      ", g_temp);
	LCD_ShowString(10, 20, tftlcd_data.width, tftlcd_data.height, 16, (u8 *)line);

	sprintf(line, "Humi: %2d %%RH    ", g_humi);
	LCD_ShowString(10, 45, tftlcd_data.width, tftlcd_data.height, 16, (u8 *)line);

	sprintf(line, "LED1: %s        ", g_led1_on ? "ON" : "OFF");
	LCD_ShowString(10, 70, tftlcd_data.width, tftlcd_data.height, 16, (u8 *)line);

	sprintf(line, "LED2: %s        ", g_led2_on ? "ON" : "OFF");
	LCD_ShowString(10, 95, tftlcd_data.width, tftlcd_data.height, 16, (u8 *)line);

	sprintf(line, "DHT11: %s       ", g_dht_ready ? "READY" : "ERROR");
	LCD_ShowString(10, 120, tftlcd_data.width, tftlcd_data.height, 16, (u8 *)line);

	sprintf(line, "LAST: %-12s", g_last_cmd);
	LCD_ShowString(10, 145, tftlcd_data.width, tftlcd_data.height, 16, (u8 *)line);
}

static void Sensor_Update(void)
{
	u8 temp;
	u8 humi;

	if ((!g_dht_ready) && (DHT11_Init() == 0))
	{
		g_dht_ready = 1;
		g_dht_warmup = 1;
		printf("DHT11 re-init ok, wait next cycle\r\n");
		return;
	}

	if (g_dht_warmup)
	{
		g_dht_warmup = 0;
		return;
	}

	if (g_dht_ready && (DHT11_Read_Data(&temp, &humi) == 0))
	{
		g_temp = temp;
		g_humi = humi;
		printf("TEMP=%d,HUMI=%d,LED1=%d,LED2=%d\r\n", g_temp, g_humi, g_led1_on, g_led2_on);
	}
	else
	{
		g_dht_ready = 0;
		printf("DHT11 read failed\r\n");
	}
}

static void HandleSerialCommand(const char *cmd)
{
	CopyLastCommand(cmd);

	if ((strcmp(cmd, "LED1=ON") == 0) || (strcmp(cmd, "LED1 ON") == 0))
	{
		LED_SetState(1, 1);
		printf("ACK:LED1=ON\r\n");
	}
	else if ((strcmp(cmd, "LED1=OFF") == 0) || (strcmp(cmd, "LED1 OFF") == 0))
	{
		LED_SetState(1, 0);
		printf("ACK:LED1=OFF\r\n");
	}
	else if ((strcmp(cmd, "LED2=ON") == 0) || (strcmp(cmd, "LED2 ON") == 0))
	{
		LED_SetState(2, 1);
		printf("ACK:LED2=ON\r\n");
	}
	else if ((strcmp(cmd, "LED2=OFF") == 0) || (strcmp(cmd, "LED2 OFF") == 0))
	{
		LED_SetState(2, 0);
		printf("ACK:LED2=OFF\r\n");
	}
	else if ((strcmp(cmd, "ALL=ON") == 0) || (strcmp(cmd, "ALL ON") == 0))
	{
		LED_SetState(1, 1);
		LED_SetState(2, 1);
		printf("ACK:ALL=ON\r\n");
	}
	else if ((strcmp(cmd, "ALL=OFF") == 0) || (strcmp(cmd, "ALL OFF") == 0))
	{
		LED_SetState(1, 0);
		LED_SetState(2, 0);
		printf("ACK:ALL=OFF\r\n");
	}
	else if (strcmp(cmd, "STATUS?") == 0)
	{
		printf("STATUS:TEMP=%d,HUMI=%d,LED1=%d,LED2=%d\r\n", g_temp, g_humi, g_led1_on, g_led2_on);
	}
	else
	{
		printf("ERR:UNKNOWN_CMD=%s\r\n", cmd);
	}
}

int main()
{
	u16 tick = 0;
	char cmd_buf[USART1_REC_LEN];

	SysTick_Init(72);
	NVIC_PriorityGroupConfig(NVIC_PriorityGroup_2);
	LED_Init();
	USART1_Init(115200);
	TFTLCD_Init();

	LED_SetState(1, 0);
	LED_SetState(2, 0);
	LCD_DrawStaticUI();

	printf("\r\n====================================\r\n");
	printf("STM32 MQTT Bridge Demo\r\n");
	printf("Use COM4 and send: LED1=ON / LED1=OFF / LED2=ON / LED2=OFF\r\n");
	printf("====================================\r\n");

	if (DHT11_Init() == 0)
	{
		g_dht_ready = 1;
		g_dht_warmup = 1;
		printf("DHT11 Check OK!\r\n");
	}
	else
	{
		g_dht_ready = 0;
		g_dht_warmup = 1;
		printf("DHT11 Check Error!\r\n");
	}

	Sensor_Update();
	LCD_UpdateRuntimeUI();

	while (1)
	{
		if (USART1_GetLine(cmd_buf, sizeof(cmd_buf)))
		{
			HandleSerialCommand(cmd_buf);
			LCD_UpdateRuntimeUI();
		}

		if (tick >= 2000)
		{
			tick = 0;
			Sensor_Update();
			LCD_UpdateRuntimeUI();
		}

		delay_ms(10);
		tick += 10;
	}
}

#include "system.h"
#include "SysTick.h"
#include "led.h"
#include "usart.h"
#include "lsens.h"
#include "tftlcd.h"
#include "dht11.h"
#include <stdio.h>
#include <string.h>
#include "stm32f10x_bkp.h"
#include "stm32f10x_pwr.h"

#define BJT_BURN_OFFSET_SEC 0u

typedef struct
{
	u16 year;
	u8 month;
	u8 day;
	u8 hour;
	u8 minute;
	u8 second;
	u8 week;
} calendar_time_t;

static calendar_time_t g_beijing_time = {2000, 1, 1, 0, 0, 0, 0};
static u8 g_lsens_value = 0;
static u8 g_temp = 0;
static u8 g_humi = 0;
static u8 g_dht_ready = 0;
static u8 g_dht_warmup = 1;
static u8 g_time_synced = 0;
static u8 g_led1_on = 0;
static u8 g_led2_on = 0;

static void BackupDomain_Init(void)
{
	RCC_APB1PeriphClockCmd(RCC_APB1Periph_PWR | RCC_APB1Periph_BKP, ENABLE);
	PWR_BackupAccessCmd(ENABLE);
}

static u8 Time_LoadFromBKP(void)
{
	u16 magic;
	u16 year;
	u16 md;
	u16 hm;
	u16 sc;
	u8 month;
	u8 day;
	u8 hour;
	u8 minute;
	u8 second;
	u8 checksum;
	u8 calc;

	BackupDomain_Init();
	magic = BKP_ReadBackupRegister(BKP_DR1);
	if (magic != 0xA55A)
	{
		return 0;
	}

	year = BKP_ReadBackupRegister(BKP_DR2);
	md = BKP_ReadBackupRegister(BKP_DR3);
	hm = BKP_ReadBackupRegister(BKP_DR4);
	sc = BKP_ReadBackupRegister(BKP_DR5);

	month = (u8)((md >> 8) & 0xFF);
	day = (u8)(md & 0xFF);
	hour = (u8)((hm >> 8) & 0xFF);
	minute = (u8)(hm & 0xFF);
	second = (u8)((sc >> 8) & 0xFF);
	checksum = (u8)(sc & 0xFF);

	calc = (u8)((year & 0xFF) ^ (year >> 8) ^ month ^ day ^ hour ^ minute ^ second);
	if (checksum != calc)
	{
		return 0;
	}

	if ((year < 2000u) || (year > 2099u))
	{
		return 0;
	}
	if ((month < 1u) || (month > 12u))
	{
		return 0;
	}
	if ((day < 1u) || (day > 31u))
	{
		return 0;
	}
	if (hour > 23u)
	{
		return 0;
	}
	if (minute > 59u)
	{
		return 0;
	}
	if (second > 59u)
	{
		return 0;
	}

	g_beijing_time.year = year;
	g_beijing_time.month = month;
	g_beijing_time.day = day;
	g_beijing_time.hour = hour;
	g_beijing_time.minute = minute;
	g_beijing_time.second = second;
	g_time_synced = 1u;
	return 1;
}

static void Time_SaveToBKP(void)
{
	u16 md;
	u16 hm;
	u16 sc;
	u8 checksum;

	BackupDomain_Init();
	md = (u16)(((u16)g_beijing_time.month << 8) | g_beijing_time.day);
	hm = (u16)(((u16)g_beijing_time.hour << 8) | g_beijing_time.minute);
	checksum = (u8)((g_beijing_time.year & 0xFF) ^ (g_beijing_time.year >> 8) ^ g_beijing_time.month ^ g_beijing_time.day ^
					g_beijing_time.hour ^ g_beijing_time.minute ^ g_beijing_time.second);
	sc = (u16)(((u16)g_beijing_time.second << 8) | checksum);

	BKP_WriteBackupRegister(BKP_DR1, 0xA55A);
	BKP_WriteBackupRegister(BKP_DR2, g_beijing_time.year);
	BKP_WriteBackupRegister(BKP_DR3, md);
	BKP_WriteBackupRegister(BKP_DR4, hm);
	BKP_WriteBackupRegister(BKP_DR5, sc);
}

static u8 IsLeapYear(u16 year)
{
	return (((year % 4u) == 0u) && (((year % 100u) != 0u) || ((year % 400u) == 0u))) ? 1u : 0u;
}

static u8 GetMonthDays(u16 year, u8 month)
{
	static const u8 month_days[12] = {31,28,31,30,31,30,31,31,30,31,30,31};

	if ((month == 2u) && IsLeapYear(year))
	{
		return 29u;
	}

	return month_days[month - 1u];
}

static void BeijingTime_Tick1s(void)
{
	u8 days_of_month;

	g_beijing_time.second++;
	if (g_beijing_time.second < 60u)
	{
		return;
	}

	g_beijing_time.second = 0u;
	g_beijing_time.minute++;
	if (g_beijing_time.minute < 60u)
	{
		return;
	}

	g_beijing_time.minute = 0u;
	g_beijing_time.hour++;
	if (g_beijing_time.hour < 24u)
	{
		return;
	}

	g_beijing_time.hour = 0u;
	g_beijing_time.day++;
	g_beijing_time.week = (g_beijing_time.week + 1u) % 7u;

	days_of_month = GetMonthDays(g_beijing_time.year, g_beijing_time.month);
	if (g_beijing_time.day <= days_of_month)
	{
		return;
	}

	g_beijing_time.day = 1u;
	g_beijing_time.month++;
	if (g_beijing_time.month <= 12u)
	{
		return;
	}

	g_beijing_time.month = 1u;
	g_beijing_time.year++;
}

static const char *GetLightLevelText(u8 value)
{
	if (value < 30u)
	{
		return "DARK";
	}
	if (value < 70u)
	{
		return "NORMAL";
	}
	return "BRIGHT";
}

static void BeijingTime_AddSeconds(u32 seconds)
{
	while (seconds > 0u)
	{
		BeijingTime_Tick1s();
		seconds--;
	}
}

static void LED_SetState(u8 index, u8 is_on)
{
	if (index == 1u)
	{
		LED1 = is_on ? 0 : 1;
		g_led1_on = is_on;
	}
	else if (index == 2u)
	{
		LED2 = is_on ? 0 : 1;
		g_led2_on = is_on;
	}
}

static u8 BeijingTime_SetFromString(const char *cmd)
{
	u32 year;
	u32 month;
	u32 day;
	u32 hour;
	u32 minute;
	u32 second;

	if (sscanf(cmd, "TIME=%u-%u-%u %u:%u:%u", &year, &month, &day, &hour, &minute, &second) != 6)
	{
		return 0;
	}

	if ((year < 2000u) || (year > 2099u))
	{
		return 0;
	}
	if ((month < 1u) || (month > 12u))
	{
		return 0;
	}
	if ((day < 1u) || (day > 31u))
	{
		return 0;
	}
	if (hour > 23u)
	{
		return 0;
	}
	if (minute > 59u)
	{
		return 0;
	}
	if (second > 59u)
	{
		return 0;
	}

	g_beijing_time.year = (u16)year;
	g_beijing_time.month = (u8)month;
	g_beijing_time.day = (u8)day;
	g_beijing_time.hour = (u8)hour;
	g_beijing_time.minute = (u8)minute;
	g_beijing_time.second = (u8)second;
	g_time_synced = 1u;
	Time_SaveToBKP();
	return 1;
}

static void HandleSerialLine(const char *line)
{
	if (line == 0)
	{
		return;
	}

	if (strncmp(line, "TIME=", 5) == 0)
	{
		if (BeijingTime_SetFromString(line))
		{
			printf("ACK:TIME\r\n");
		}
		else
		{
			printf("ERR:TIME_FORMAT\r\n");
		}
	}
	else if (strcmp(line, "TIME?") == 0)
	{
		printf("TIME=%04u-%02u-%02u %02u:%02u:%02u\r\n",
			   g_beijing_time.year,
			   g_beijing_time.month,
			   g_beijing_time.day,
			   g_beijing_time.hour,
			   g_beijing_time.minute,
			   g_beijing_time.second);
	}
	else if ((strcmp(line, "LED1=ON") == 0) || (strcmp(line, "LED1 ON") == 0))
	{
		LED_SetState(1u, 1u);
		printf("ACK:LED1=ON\r\n");
	}
	else if ((strcmp(line, "LED1=OFF") == 0) || (strcmp(line, "LED1 OFF") == 0))
	{
		LED_SetState(1u, 0u);
		printf("ACK:LED1=OFF\r\n");
	}
	else if ((strcmp(line, "LED2=ON") == 0) || (strcmp(line, "LED2 ON") == 0))
	{
		LED_SetState(2u, 1u);
		printf("ACK:LED2=ON\r\n");
	}
	else if ((strcmp(line, "LED2=OFF") == 0) || (strcmp(line, "LED2 OFF") == 0))
	{
		LED_SetState(2u, 0u);
		printf("ACK:LED2=OFF\r\n");
	}
	else if ((strcmp(line, "ALL=ON") == 0) || (strcmp(line, "ALL ON") == 0))
	{
		LED_SetState(1u, 1u);
		LED_SetState(2u, 1u);
		printf("ACK:ALL=ON\r\n");
	}
	else if ((strcmp(line, "ALL=OFF") == 0) || (strcmp(line, "ALL OFF") == 0))
	{
		LED_SetState(1u, 0u);
		LED_SetState(2u, 0u);
		printf("ACK:ALL=OFF\r\n");
	}
	else if (strcmp(line, "STATUS?") == 0)
	{
		printf("STATUS:TIME=%04u-%02u-%02u %02u:%02u:%02u,TEMP=%d,HUMI=%d,LIGHT=%u,LED1=%u,LED2=%u\r\n",
			   g_beijing_time.year,
			   g_beijing_time.month,
			   g_beijing_time.day,
			   g_beijing_time.hour,
			   g_beijing_time.minute,
			   g_beijing_time.second,
			   g_temp,
			   g_humi,
			   g_lsens_value,
			   g_led1_on,
			   g_led2_on);
	}
}

static void DHT11_Update(void)
{
	u8 temp;
	u8 humi;

	if ((!g_dht_ready) && (DHT11_Init() == 0u))
	{
		g_dht_ready = 1u;
		g_dht_warmup = 1u;
		printf("DHT11 re-init ok, wait next cycle\r\n");
		return;
	}

	if (g_dht_warmup)
	{
		g_dht_warmup = 0u;
		return;
	}

	if (g_dht_ready && (DHT11_Read_Data(&temp, &humi) == 0u))
	{
		g_temp = temp;
		g_humi = humi;
		printf("TEMP=%d,HUMI=%d\r\n", g_temp, g_humi);
	}
	else
	{
		g_dht_ready = 0u;
		printf("DHT11 read failed\r\n");
	}
}

static void LCD_DrawStaticUI(void)
{
	BACK_COLOR = WHITE;
	LCD_Clear(WHITE);
}

static void LCD_UpdateRuntimeUI(void)
{
	char line[40];

	FRONT_COLOR = RED;
	sprintf(line, "Date: %04u-%02u-%02u   ", g_beijing_time.year, g_beijing_time.month, g_beijing_time.day);
	LCD_ShowString(10, 20, tftlcd_data.width, tftlcd_data.height, 16, (u8 *)line);

	FRONT_COLOR = BLACK;
	if (g_time_synced)
	{
		sprintf(line, "Time: %02u:%02u:%02u   ", g_beijing_time.hour, g_beijing_time.minute, g_beijing_time.second);
	}
	else
	{
		sprintf(line, "Time: --:--:--   ");
	}
	LCD_ShowString(10, 50, tftlcd_data.width, tftlcd_data.height, 16, (u8 *)line);

	FRONT_COLOR = BLUE;
	sprintf(line, "Temp: %2u C       ", g_temp);
	LCD_ShowString(10, 80, tftlcd_data.width, tftlcd_data.height, 16, (u8 *)line);

	FRONT_COLOR = CYAN;
	sprintf(line, "Humi: %2u %%RH    ", g_humi);
	LCD_ShowString(10, 110, tftlcd_data.width, tftlcd_data.height, 16, (u8 *)line);

	FRONT_COLOR = GREEN;
	sprintf(line, "Light: %3u %%       ", g_lsens_value);
	LCD_ShowString(10, 140, tftlcd_data.width, tftlcd_data.height, 16, (u8 *)line);

	FRONT_COLOR = MAGENTA;
	sprintf(line, "Level: %-6s    ", GetLightLevelText(g_lsens_value));
	LCD_ShowString(10, 170, tftlcd_data.width, tftlcd_data.height, 16, (u8 *)line);

	FRONT_COLOR = g_dht_ready ? GREEN : RED;
	sprintf(line, "DHT11: %-5s     ", g_dht_ready ? "READY" : "ERROR");
	LCD_ShowString(10, 200, tftlcd_data.width, tftlcd_data.height, 16, (u8 *)line);
}

/*******************************************************************************
* �� �� ��         : main
* ��������		   : ������
* ��    ��         : ��
* ��    ��         : ��
*******************************************************************************/
int main()
{
	u16 light_tick = 0u;
	u16 second_tick = 0u;
	u16 dht_tick = 0u;
	char cmd_buf[USART1_REC_LEN];

	SysTick_Init(72);
	NVIC_PriorityGroupConfig(NVIC_PriorityGroup_2);
	LED_Init();
	USART1_Init(115200);
	Lsens_Init();
	TFTLCD_Init();

	LED_SetState(1u, 0u);
	LED_SetState(2u, 0u);
	g_lsens_value = Lsens_Get_Val();
	BeijingTime_AddSeconds(BJT_BURN_OFFSET_SEC);
	Time_LoadFromBKP();

	LCD_DrawStaticUI();
	if (DHT11_Init() == 0u)
	{
		g_dht_ready = 1u;
		g_dht_warmup = 1u;
		printf("DHT11 Check OK!\r\n");
	}
	else
	{
		g_dht_ready = 0u;
		g_dht_warmup = 1u;
		printf("DHT11 Check Error!\r\n");
	}

	DHT11_Update();
	LCD_UpdateRuntimeUI();

	printf("\r\n====================================\r\n");
	printf("Light + DHT11 + Beijing Clock\r\n");
	printf("Start BJT(+%us): %04u-%02u-%02u %02u:%02u:%02u\r\n",
		   BJT_BURN_OFFSET_SEC,
		   g_beijing_time.year,
		   g_beijing_time.month,
		   g_beijing_time.day,
		   g_beijing_time.hour,
		   g_beijing_time.minute,
		   g_beijing_time.second);
	printf("====================================\r\n");
	printf("Waiting TIME=YYYY-MM-DD HH:MM:SS from PC...\r\n");

	while (1)
	{
		delay_ms(10);
		light_tick += 10u;
		second_tick += 10u;
		dht_tick += 10u;

		if (USART1_GetLine(cmd_buf, sizeof(cmd_buf)))
		{
			HandleSerialLine(cmd_buf);
			LCD_UpdateRuntimeUI();
		}

		if (light_tick >= 500u)
		{
			light_tick = 0u;
			g_lsens_value = Lsens_Get_Val();
			printf("Light: %u %%\r\n", g_lsens_value);
			LCD_UpdateRuntimeUI();
		}

		if (dht_tick >= 2000u)
		{
			dht_tick = 0u;
			DHT11_Update();
			LCD_UpdateRuntimeUI();
		}

		if (second_tick >= 1000u)
		{
			second_tick = 0u;
			if (g_time_synced)
			{
				BeijingTime_Tick1s();
			}
			LCD_UpdateRuntimeUI();
		}
	}
}

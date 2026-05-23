#include "system.h"
#include "SysTick.h"
#include "led.h"
#include "usart.h"
#include "wifi_config.h"
#include "wifi_function.h"
#include "adc_temp.h"


void (*pNet_Test)(void);

int main()
{
	SysTick_Init(72);
	NVIC_PriorityGroupConfig(NVIC_PriorityGroup_2);  //�ж����ȼ����� ��2��
	USART1_Init(115200); // PC调试串口
	LED_Init();
	ADC_Temp_Init();
	WiFi_Config();

	printf("\r\n====================================\r\n");
	printf("STM32 + ESP8266 Diagnostic Demo\r\n");
	printf("====================================\r\n");

	ESP8266_Diagnostic_Test();

	while(1)
	{
		delay_ms(1000);
	}
}

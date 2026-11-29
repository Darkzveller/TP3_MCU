/* TP3 MCU - Identification DS2401 - STM32F103RB / CMSIS */
#define NON_BLOQUANT 1  /* 1 = non bloquant ; 0 = bloquant */
#define FREQUENCE_BADGE_HZ 10U

/* Tests unitaires de la partie 2.4, uniquement en mode bloquant :
 * 0 = lecture complete du badge a 10 Hz (normal)
 * 1 = RESET ; 2 = WRITE 1 ; 3 = WRITE 0 ; 4 = READ
 * Les tests isoles repetent le motif avec une pause de 1 ms (sujet). */
#define TEST_MOTIF_BLOQUANT 0

#if (NON_BLOQUANT != 0) && (NON_BLOQUANT != 1)
#error NON_BLOQUANT doit valoir 0 ou 1
#endif
#if FREQUENCE_BADGE_HZ == 0U
#error Frequence nulle interdite
#elif (1000U % FREQUENCE_BADGE_HZ) != 0U
#error Frequence incompatible avec un SysTick de 1 ms
#endif
#if TEST_MOTIF_BLOQUANT < 0 || TEST_MOTIF_BLOQUANT > 4
#error TEST_MOTIF_BLOQUANT invalide
#endif
#define PERIODE_BADGE_MS (1000U / FREQUENCE_BADGE_HZ)
#define TIMEOUT_TRANSACTION_MS 50U

/* ======================== PARTIE COMMUNE ======================== */
#include "stm32f10x.h"
#include <stdint.h>
#include <stdio.h>
#include <stdarg.h>

typedef enum
{
	GPIO_INPUT_ANALOG = 0x0,
	GPIO_OUTPUT_PP_10MHZ = 0x1,
	GPIO_OUTPUT_PP_2MHZ = 0x2,
	GPIO_OUTPUT_PP_50MHZ = 0x3,

	GPIO_INPUT_FLOATING = 0x4,
	GPIO_OUTPUT_OD_10MHZ = 0x5,
	GPIO_OUTPUT_OD_2MHZ = 0x6,
	GPIO_OUTPUT_OD_50MHZ = 0x7,

	GPIO_INPUT_PULL = 0x8,

	GPIO_AF_PP_10MHZ = 0x9,
	GPIO_AF_PP_2MHZ = 0xA,
	GPIO_AF_PP_50MHZ = 0xB,

	GPIO_AF_OD_10MHZ = 0xD,
	GPIO_AF_OD_2MHZ = 0xE,
	GPIO_AF_OD_50MHZ = 0xF

} GPIO_Config_t;

typedef enum
{
	GPIO_LOW = 0,
	GPIO_HIGH = 1

} GPIO_State_t;

void GPIO_InitPin(GPIO_TypeDef *GPIOx, uint8_t pin, GPIO_Config_t config, GPIO_State_t defaultState)
{
	uint32_t shift;

	if (pin > 15)
		return;

	/* ==========================
	   Activation horloge GPIO
	   ========================== */

	if (GPIOx == GPIOA)
	{
		RCC->APB2ENR |= RCC_APB2ENR_IOPAEN;
	}
	else if (GPIOx == GPIOB)
	{
		RCC->APB2ENR |= RCC_APB2ENR_IOPBEN;
	}
	else if (GPIOx == GPIOC)
	{
		RCC->APB2ENR |= RCC_APB2ENR_IOPCEN;
	}
	else if (GPIOx == GPIOD)
	{
		RCC->APB2ENR |= RCC_APB2ENR_IOPDEN;
	}
	else
	{
		return;
	}

	/* ==========================
	   Etat par d�faut
	   ========================== */

	if (defaultState == GPIO_HIGH)
	{
		GPIOx->BSRR = (1U << pin);
	}
	else
	{
		GPIOx->BRR = (1U << pin);
	}

	/* ==========================
	   Configuration
	   ========================== */

	if (pin < 8)
	{
		shift = pin * 4;

		GPIOx->CRL &= ~(0xFU << shift);
		GPIOx->CRL |= ((uint32_t)config << shift);
	}
	else
	{
		shift = (pin - 8) * 4;

		GPIOx->CRH &= ~(0xFU << shift);
		GPIOx->CRH |= ((uint32_t)config << shift);
	}
}
GPIO_State_t GPIO_ReadPin(GPIO_TypeDef *GPIOx, uint8_t pin)
{
	if (pin > 15)
		return GPIO_LOW;

	// IDR = Input Data Register
	if (GPIOx->IDR & (1U << pin))
	{
		return GPIO_HIGH;
	}
	else
	{
		return GPIO_LOW;
	}
}

void config_usart2(uint32_t cpu_freq_hz, uint32_t baudrate)
{
	uint32_t pclk1_freq;
	uint32_t ppre1;
	uint32_t apb1_div;
	uint32_t usartdiv_x16;
	uint32_t mantissa;
	uint32_t fraction;

	/* =========================================================
	 * 1. CONFIGURATION DES ENTREES / SORTIES DE L'USART2
	 * ========================================================= */

	/* Activation horloge GPIOA */
	RCC->APB2ENR |= (1U << 2);

	/*
	 * USART2 :
	 * PA2 = TX
	 * PA3 = RX
	 *
	 * PA2 :
	 * MODE2 = 01 -> sortie 10 MHz
	 * CNF2  = 10 -> Alternate Function Push-Pull
	 *
	 * PA3 :
	 * MODE3 = 00 -> entrée
	 * CNF3  = 01 -> entrée flottante
	 */

	GPIOA->CRL &= ~(0xFFU << 8);
	GPIOA->CRL |= (0x49U << 8);

	/* =========================================================
	 * 2. ACTIVATION HORLOGE USART2
	 * ========================================================= */

	RCC->APB1ENR |= (1U << 17);

	/* =========================================================
	 * 3. DETERMINATION DE LA FREQUENCE APB1
	 * ========================================================= */

	/*
	 * USART2 est connecté au bus APB1.
	 *
	 * On récupère PPRE1 = bits [10:8] de RCC_CFGR.
	 */

	ppre1 = (RCC->CFGR >> 8) & 0x7U;

	/*
	 * PPRE1 :
	 *
	 * 0xx = HCLK / 1
	 * 100 = HCLK / 2
	 * 101 = HCLK / 4
	 * 110 = HCLK / 8
	 * 111 = HCLK / 16
	 */

	if (ppre1 < 4U)
	{
		apb1_div = 1U;
	}
	else
	{
		apb1_div = 1U << (ppre1 - 3U);
	}

	/*
	 * Fréquence réellement reçue par USART2
	 */
	pclk1_freq = cpu_freq_hz / apb1_div;

	/* =========================================================
	 * 4. CALCUL AUTOMATIQUE DU BAUDRATE
	 * ========================================================= */

	/*
	 * USARTDIV = PCLK1 / (16 * Baudrate)
	 *
	 * Mais comme BRR contient directement :
	 *
	 * Mantisse * 16 + Fraction
	 *
	 * on peut calculer :
	 *
	 * USARTDIV_x16 = PCLK1 / Baudrate
	 *
	 * Le + baudrate/2 permet d'arrondir au plus proche.
	 */

	usartdiv_x16 = (pclk1_freq + (baudrate / 2U)) / baudrate;

	/*
	 * Partie entière
	 */
	mantissa = usartdiv_x16 / 16U;

	/*
	 * Partie fractionnaire
	 */
	fraction = usartdiv_x16 % 16U;

	/*
	 * BRR :
	 *
	 * [15:4] = mantisse
	 * [3:0]  = fraction
	 */
	USART2->BRR = (mantissa << 4) | fraction;

	/* ---------------------------------------------------------
	 * USART_CR2
	 * 1 bit de stop
	 * ---------------------------------------------------------
	 *
	 * STOP[1:0] = bits [13:12]
	 * 00 = 1 bit de stop
	 */

	USART2->CR2 &= ~(0x3U << 12);

	/* ---------------------------------------------------------
	 * USART_CR3
	 * Pas de contrôle de flux matériel RTS / CTS
	 * ---------------------------------------------------------
	 *
	 * CTSE = bit 9 = 0
	 * RTSE = bit 8 = 0
	 */

	USART2->CR3 &= ~((1U << 9) |
					 (1U << 8));

	/* ---------------------------------------------------------
	 * USART_CR1
	 * ---------------------------------------------------------
	 *
	 * UE  = 1 -> bit 13 : USART activé
	 * M   = 0 -> bit 12 : mot de 8 bits
	 * PCE = 0 -> bit 10 : pas de parité
	 * TE  = 1 -> bit 3  : transmission activée
	 * RE  = 1 -> bit 2  : réception activée
	 */

	/* On efface d'abord tous les champs que l'on veut configurer */
	USART2->CR1 &= ~((1U << 13) |
					 (1U << 12) |
					 (1U << 10) |
					 (1U << 3) |
					 (1U << 2));

	USART2->CR1 |= ((1U << 13) |
					(1U << 3) |
					(1U << 2));
}
#include <stdbool.h>

/* TP3 : identification par badge DS2401 - STM32F103RB / CMSIS.
 * TIM3 remap partiel : PB4 = DQ (CH1), PB5 = espion (CH2), CH3 interne.
 * SWJ_CFG = 001 : libere seulement NJTRST (PB4), JTAG et SWD actifs.
 * DQ doit avoir une resistance de 3,3 kOhm (ou 4,7 kOhm) vers 3,3 V.
 * PA6/PA7 restent disponibles pour SPI1.
 */

#define OC1(mode) ((uint32_t)(mode) << 4)
#define OC2(mode) ((uint32_t)(mode) << 12)
#define ACTIF_SUR_COMPARAISON   1U
#define INACTIF_SUR_COMPARAISON 2U
#define FORCE_INACTIF           4U
#define FORCE_ACTIF             5U

#define OW_RESET_D1 500U
#define OW_RESET_D2 570U
#define OW_RESET_D3 1020U
#define OW_WRITE1_D1 6U
#define OW_WRITE0_D1 65U
#define OW_READ_D1 3U
/* CH2 declenche avant 15 us pour laisser le temps d'entrer dans l'ISR. */
#define OW_READ_D2 11U
#define OW_SLOT_D3 80U
#define OW_READ_ROM 0x33U
#define OW_ROM_SIZE 8U

#define FLAG_Fin_Motif       (1U << 0)
#define FLAG_IButton_Present (1U << 1)
#define FLAG_Octet_Transmis  (1U << 2)
#define FLAG_Octet_Recu      (1U << 3)
#define FLAG_BADGE_VU        (1U << 4)

volatile uint8_t etat_one_wire = 1U;
volatile uint8_t motif_one_wire_fini = 1U;
volatile uint8_t Status_Onewire = 0U;
volatile uint8_t FLAG_BADGE = 0U;
static volatile uint32_t temps_ms = 0U;
static volatile uint8_t demande_badge = 0U;
static volatile uint32_t tempo_badge_ms = 0U;
static uint8_t badge_rom[OW_ROM_SIZE];
static bool timer_ok = false;

/* Diagnostics consultables dans le debugger Keil, sans saturer USART2. */
static volatile uint16_t diag_reset_cnt;
static volatile uint8_t diag_reset_sample, diag_reset_end;
static volatile uint16_t diag_read_cnt[8][8];
static volatile uint8_t diag_read_sample[8][8], diag_read_end[8][8];
/* Compteur de transactions lancees, observable dans Keil. */
volatile uint32_t nombre_interrogations = 0U;

/* ===== GPIO et LED : actives a 0 (cathodes vers GPIO) ===== */
static void LED_Rouge(uint8_t on)
{
    GPIOB->BSRR = on ? (1U << 16) : (1U << 0);
}

static void LED_Verte(uint8_t on)
{
    GPIOB->BSRR = on ? (1U << 17) : (1U << 1);
}

static void init_led(void)
{
    GPIO_InitPin(GPIOA, 5U, GPIO_OUTPUT_PP_2MHZ, GPIO_LOW);
    GPIO_InitPin(GPIOB, 0U, GPIO_OUTPUT_PP_2MHZ, GPIO_HIGH);
    GPIO_InitPin(GPIOB, 1U, GPIO_OUTPUT_PP_2MHZ, GPIO_HIGH);
}

static void LED_Carte(uint8_t on)
{
    GPIOA->BSRR = on ? (1U << 5) : (1U << 21);
}

void SysTick_Handler(void)
{
    temps_ms++;
    if (++tempo_badge_ms >= PERIODE_BADGE_MS) {
        tempo_badge_ms = 0U;
        demande_badge = 1U;
    }
}

/* ===== Partie 2.1 : broches OneWire ===== */
void init_pin_onewire(void)
{
    uint32_t map;
    RCC->APB2ENR |= RCC_APB2ENR_AFIOEN | RCC_APB2ENR_IOPBEN;
    (void)RCC->APB2ENR;

    /* TIM3_REMAP = 10 : CH1 PB4, CH2 PB5.
     * SWJ_CFG = 001 : JTAG et SWD actifs, seul NJTRST libere.
     * SWJ_CFG est en ecriture seule : effacer sa valeur relue.
     * Une seule ecriture MAPR, autres remappings conserves. */
    map = AFIO->MAPR;
    map &= ~((3U << 10) | (7U << 24));
    AFIO->MAPR = map | (2U << 10) | (1U << 24);

    GPIO_InitPin(GPIOB, 4U, GPIO_AF_OD_2MHZ, GPIO_HIGH);
    GPIO_InitPin(GPIOB, 5U, GPIO_AF_PP_2MHZ, GPIO_LOW);
}

/* ===== Partie 2.2 : configuration commune du timer ===== */
void init_timer(void)
{
    uint32_t ppre1 = (RCC->CFGR >> 8) & 7U;
    uint32_t tim3_hz = SystemCoreClock;
    if (ppre1 >= 4U) tim3_hz >>= (ppre1 - 4U);
    /* Ne pas produire de motifs hors specification si horloge incorrecte. */
    if (tim3_hz < 1000000U || tim3_hz % 1000000U != 0U ||
        tim3_hz / 1000000U > 65536U) return;

    RCC->APB1ENR |= RCC_APB1ENR_TIM3EN;
    (void)RCC->APB1ENR;
    RCC->APB1RSTR |= RCC_APB1RSTR_TIM3RST;
    RCC->APB1RSTR &= ~RCC_APB1RSTR_TIM3RST;
    TIM3->PSC = tim3_hz / 1000000U - 1U;
    TIM3->ARR = 0xFFFFU;
    TIM3->CCMR1 = OC1(FORCE_ACTIF) | OC2(FORCE_INACTIF);
    TIM3->CCMR2 = 0U; /* CH3 : comparaison interne, aucune broche. */
    TIM3->CCER = TIM_CCER_CC1E | TIM_CCER_CC2E;
    TIM3->EGR = TIM_EGR_UG;
    TIM3->SR = 0U;
    TIM3->DIER = 0U;
    NVIC_ClearPendingIRQ(TIM3_IRQn);
    NVIC_SetPriority(TIM3_IRQn, 0U);
    NVIC_EnableIRQ(TIM3_IRQn);
    timer_ok = true;
}

/* D1 : liberation DQ, D2 : lecture, D3 : fin du motif (en us).
 * Pour les motifs d'ecriture D2 reste valide, la lecture est ignoree.
 * Appel uniquement quand TIM3 est arrete. */
void init_motif(uint16_t D1, uint16_t D2, uint16_t D3)
{
    uint32_t masque_it;
    if (!timer_ok || !D1 || !D2 || D1 >= D3 || D2 >= D3) return;
    masque_it = __get_PRIMASK();
    __disable_irq();
    TIM3->CR1 &= ~TIM_CR1_CEN;
    TIM3->DIER = 0U;
    TIM3->CCR1 = D1;
    TIM3->CCR2 = D2;
    TIM3->CCR3 = D3;
    TIM3->EGR = TIM_EGR_UG;
    TIM3->SR = 0U;
    motif_one_wire_fini = 0U;
    Status_Onewire &= (uint8_t)~FLAG_Fin_Motif;
    TIM3->DIER = TIM_DIER_CC2IE | TIM_DIER_CC3IE;
    /* Au premier tick CNT passe de 0xffff a 0. Les deux fronts de DQ
     * sont ainsi produits par le materiel, meme si le CPU est interrompu.
     * CH1 PWM2 : bas si CNT < D1, relache ensuite.
     * CH2 PWM1 : haut si CNT < D2, bas ensuite. */
    TIM3->CNT = 0xFFFFU;
    TIM3->CCMR1 = OC1(7U) | OC2(6U);
    TIM3->CR1 |= TIM_CR1_CEN;
    __set_PRIMASK(masque_it);
}

static void motif_reset(void) { init_motif(OW_RESET_D1, OW_RESET_D2, OW_RESET_D3); }
static void motif_ecriture(uint8_t bit)
{
    init_motif(bit ? OW_WRITE1_D1 : OW_WRITE0_D1, OW_READ_D2, OW_SLOT_D3);
}
static void motif_lecture(void) { init_motif(OW_READ_D1, OW_READ_D2, OW_SLOT_D3); }

/* CRC Dallas / Maxim : x^8 + x^5 + x^4 + 1 (forme reflechie 0x8C). */
uint8_t ONEWIRE_CRC8(const uint8_t *data, uint8_t taille)
{
    uint8_t crc = 0U, i, j, octet, mix;
    for (i = 0U; i < taille; i++) {
        octet = data[i];
        for (j = 0U; j < 8U; j++) {
            mix = (uint8_t)((crc ^ octet) & 1U);
            crc >>= 1;
            if (mix) crc ^= 0x8CU;
            octet >>= 1;
        }
    }
    return crc;
}
static bool ROM_valide(const uint8_t rom[OW_ROM_SIZE])
{
    return rom[0] == 0x01U && ONEWIRE_CRC8(rom, 7U) == rom[7];
}

static bool prendre_demande_badge(void)
{
    uint32_t masque = __get_PRIMASK();
    bool demande;
    __disable_irq();
    demande = demande_badge != 0U;
    demande_badge = 0U;
    __set_PRIMASK(masque);
    return demande;
}

static void relancer_tempo_badge(void)
{
    uint32_t masque = __get_PRIMASK();
    __disable_irq();
    demande_badge = 0U;
    tempo_badge_ms = 0U;
    __set_PRIMASK(masque);
}

/* Remet le bus au repos si une interruption TIM3 manque. */
static void arreter_motif(void)
{
    uint32_t masque = __get_PRIMASK();
    __disable_irq();
    TIM3->DIER = 0U;
    TIM3->CR1 &= ~TIM_CR1_CEN;
    TIM3->CCMR1 = OC1(FORCE_ACTIF) | OC2(FORCE_INACTIF);
    TIM3->SR = 0U;
    NVIC_ClearPendingIRQ(TIM3_IRQn);
    motif_one_wire_fini = 1U;
    Status_Onewire = 0U;
    __set_PRIMASK(masque);
}

/* Initialisation commune sans temporisation active. */
static bool init_materiel(void)
{
    SystemCoreClockUpdate();
    config_usart2(SystemCoreClock, 9600U);
    init_led();
    if (SysTick_Config(SystemCoreClock / 1000U) != 0U) return false;
    NVIC_SetPriority(SysTick_IRQn, 3U);
    init_timer();
    if (!timer_ok) return false;
    init_pin_onewire();
    return true;
}

/* Les fonctions serie ont une implementation propre a chaque mode. */
void Serial_WriteChar(char c);
void Serial_WriteString(const char *str);
/*
 * Fonction équivalente à printf()
 *
 * Exemple :
 *
 * Serial_Print("Bonjour\r\n");
 * Serial_Print("Valeur = %d\r\n", valeur);
 * Serial_Print("X=%d Y=%d Z=%d\r\n", x, y, z);
 */
void Serial_Print(const char *format, ...)
{
	char buffer[128];

	va_list args;

	/* Récupération des arguments après format */
	va_start(args, format);

	/* Transformation en chaîne de caractères */
	vsnprintf(buffer, sizeof(buffer), format, args);

	va_end(args);

	/* Envoi sur USART2 */
	Serial_WriteString(buffer);
}
/*
 * Equivalent de Serial.println()
 *
 * Ajoute automatiquement :
 *
 * \r = retour au début de la ligne
 * \n = passage à la ligne suivante
 */
void Serial_Println(const char *format, ...)
{
	char buffer[128];

	va_list args;

	va_start(args, format);

	vsnprintf(buffer, sizeof(buffer), format, args);

	va_end(args);

	Serial_WriteString(buffer);

	/*
	 * Retour au début de la ligne
	 */
	Serial_WriteChar('\r');

	/*
	 * Passage à la ligne suivante
	 */
	Serial_WriteChar('\n');
}

/* Une seule ligne courte par interrogation (9600 bauds, 8N1). */
static void erreur_bus(const char *message)
{
    LED_Carte(0U); LED_Verte(0U); LED_Rouge(1U);
    Serial_Println("[ERREUR] %s", message);
}

static void badge_absent(void)
{
    LED_Carte(0U); LED_Verte(0U); LED_Rouge(0U);
    Serial_Println("[ABSENT] Aucun badge");
}

static void verifier_rom(void)
{
    uint8_t i, bit;
    for (i = 0U; i < OW_ROM_SIZE; ++i) {
        for (bit = 0U; bit < 8U; ++bit) {
            if (!diag_read_end[i][bit]) {
                erreur_bus("DQ bas en fin de creneau");
                return;
            }
            if (diag_read_cnt[i][bit] > 15U) {
                erreur_bus("Lecture tardive (>15 us)");
                return;
            }
        }
    }
    if (!ROM_valide(badge_rom)) {
        erreur_bus("Famille ou CRC incorrect");
        return;
    }
    LED_Carte(1U); LED_Rouge(0U); LED_Verte(1U);
    FLAG_BADGE |= FLAG_BADGE_VU;
}

static void envoyer_badge_si_vu(void)
{
    if (FLAG_BADGE & FLAG_BADGE_VU) {
        Serial_Println("[OK DS2401] ROM: %02X %02X %02X %02X %02X %02X %02X %02X",
            (unsigned)badge_rom[0], (unsigned)badge_rom[1],
            (unsigned)badge_rom[2], (unsigned)badge_rom[3],
            (unsigned)badge_rom[4], (unsigned)badge_rom[5],
            (unsigned)badge_rom[6], (unsigned)badge_rom[7]);
        FLAG_BADGE &= (uint8_t)~FLAG_BADGE_VU;
    }
}

#if NON_BLOQUANT
/* ===============================================================
 * PARTIE 3 : VERSION NON BLOQUANTE
 * Aucune attente active de TIM3, de SysTick ou de l'USART2.
 * =============================================================== */

/* USART2 non bloquant : file FIFO, videe au fil du main.
 * Un seul producteur/consommateur (main), aucun acces depuis une IT.
 * En cas de saturation, le caractere est abandonne, jamais d'attente. */
#define SERIAL_FIFO_SIZE 512U
static char serial_fifo[SERIAL_FIFO_SIZE];
static uint16_t serial_head, serial_tail;
volatile uint32_t serial_octets_perdus;

void Serial_WriteChar(char c)
{
    uint16_t next = (uint16_t)((serial_head + 1U) % SERIAL_FIFO_SIZE);
    if (next == serial_tail) { serial_octets_perdus++; return; }
    serial_fifo[serial_head] = c;
    serial_head = next;
}

void Serial_WriteString(const char *str)
{
    while (*str != '\0') Serial_WriteChar(*str++); /* Parcours fini en RAM. */
}

static void Serial_Service(void)
{
    if (serial_head != serial_tail && (USART2->SR & USART_SR_TXE)) {
        USART2->DR = (uint8_t)serial_fifo[serial_tail];
        serial_tail = (uint16_t)((serial_tail + 1U) % SERIAL_FIFO_SIZE);
    }
}

/* Test LED non bloquant, execute une fois au demarrage. */
static bool Test_LED_NB(void)
{
    static uint8_t phase = 0U;
    static uint32_t debut;
    uint32_t now = temps_ms;
    switch (phase) {
    case 0: Serial_Println("Test LED rouge (PB0)"); LED_Rouge(1U);
            debut = now; phase = 1U; break;
    case 1: if (now - debut >= 500U) { LED_Rouge(0U); debut = now; phase = 2U; } break;
    case 2: if (now - debut >= 200U) { Serial_Println("Test LED verte (PB1)");
            LED_Verte(1U); debut = now; phase = 3U; } break;
    case 3: if (now - debut >= 500U) { LED_Verte(0U); debut = now; phase = 4U; } break;
    case 4: if (now - debut >= 200U) { Serial_Println("Fin du test LED"); phase = 5U; } break;
    default: return true;
    }
    return false;
}

volatile uint8_t NUM_Bit_Onewire = 0U;
volatile uint8_t Octet_data_Onewire = 0U;
static volatile uint8_t index_rom = 0U;
/* Machine a etats executee uniquement dans l'interruption TIM3, sauf
 * l'amorcage d'une operation lorsque le timer est arrete. */
typedef enum {
    OW_IT_REPOS, OW_IT_RESET, OW_IT_ENVOI, OW_IT_RECEPTION
} OW_IT_State;
volatile OW_IT_State MAE_Onewire_It = OW_IT_REPOS;

typedef enum {
    BADGE_REPOS, BADGE_ATTENTE_RESET, BADGE_ATTENTE_ENVOI,
    BADGE_ATTENTE_RECEPTION
} OW_Badge_State;
OW_Badge_State MAE_Onewire_Badge = BADGE_REPOS;

/* MAE 1 : interruptions TIM3 CH2/CH3, enchainement automatique des bits. */
void TIM3_IRQHandler(void)
{
    uint16_t sample_time;
    if ((TIM3->SR & TIM_SR_CC2IF) && (TIM3->DIER & TIM_DIER_CC2IE)) {
        /* Lire le niveau physique du bus OneWire sur PB4. */
        etat_one_wire = (uint8_t)((GPIOB->IDR >> 4) & 1U);
        sample_time = (uint16_t)TIM3->CNT;
        /* CNT est lu juste APRES l'echantillonnage de PB4. */
        if (MAE_Onewire_It == OW_IT_RESET) {
            diag_reset_cnt = sample_time;
            diag_reset_sample = etat_one_wire;
        } else if (MAE_Onewire_It == OW_IT_RECEPTION && NUM_Bit_Onewire < 8U) {
            diag_read_cnt[index_rom][NUM_Bit_Onewire] = sample_time;
            diag_read_sample[index_rom][NUM_Bit_Onewire] = etat_one_wire;
        }
        TIM3->SR = (uint16_t)~TIM_SR_CC2IF;
    }
    if ((TIM3->SR & TIM_SR_CC3IF) && (TIM3->DIER & TIM_DIER_CC3IE)) {
        TIM3->CR1 &= ~TIM_CR1_CEN;
        TIM3->DIER = 0U;
        TIM3->SR = (uint16_t)~TIM_SR_CC3IF;
        /* Mesurer DQ AVANT de forcer le retour au repos. */
        if (MAE_Onewire_It == OW_IT_RESET) {
            diag_reset_end = (uint8_t)((GPIOB->IDR >> 4) & 1U);
        } else if (MAE_Onewire_It == OW_IT_RECEPTION && NUM_Bit_Onewire < 8U) {
            diag_read_end[index_rom][NUM_Bit_Onewire] = (uint8_t)((GPIOB->IDR >> 4) & 1U);
        }
        /* Garantir le repos meme lors d'un changement d'etat. */
        TIM3->CCMR1 = OC1(FORCE_ACTIF) | OC2(FORCE_INACTIF);
        motif_one_wire_fini = 1U;
        Status_Onewire |= FLAG_Fin_Motif;

        switch (MAE_Onewire_It) {
        case OW_IT_RESET:
            if (etat_one_wire == 0U && diag_reset_end == 1U) Status_Onewire |= FLAG_IButton_Present;
            MAE_Onewire_It = OW_IT_REPOS;
            break;
        case OW_IT_ENVOI:
            if (++NUM_Bit_Onewire < 8U) {
                motif_ecriture((uint8_t)((Octet_data_Onewire >> NUM_Bit_Onewire) & 1U));
            } else {
                MAE_Onewire_It = OW_IT_REPOS;
                Status_Onewire |= FLAG_Octet_Transmis;
            }
            break;
        case OW_IT_RECEPTION:
            if (etat_one_wire) Octet_data_Onewire |= (uint8_t)(1U << NUM_Bit_Onewire);
            if (++NUM_Bit_Onewire < 8U) {
                motif_lecture();
            } else {
                MAE_Onewire_It = OW_IT_REPOS;
                Status_Onewire |= FLAG_Octet_Recu;
            }
            break;
        default:
            break; /* Aucune operation en cours. */
        }
    }
}

/* ===== Partie 3 : lecture non bloquante, machine a etats dans le main =====
 * Les amorcages suivants ne sont executes que lorsque l'IT a fini.
 * Le TIM3 ne tourne pas pendant les modifications des variables partagees.
 */
static void RESET_ONEWIRE_NB(void)
{
    Status_Onewire = 0U;
    MAE_Onewire_It = OW_IT_RESET;
    motif_reset();
}
static void ENVOI_OCTET_ONEWIRE_NB(uint8_t octet)
{
    Status_Onewire &= (uint8_t)~FLAG_Octet_Transmis;
    NUM_Bit_Onewire = 0U;
    Octet_data_Onewire = octet;
    MAE_Onewire_It = OW_IT_ENVOI;
    motif_ecriture(octet & 1U);
}
static void LECTURE_OCTET_ONEWIRE_NB(void)
{
    Status_Onewire &= (uint8_t)~FLAG_Octet_Recu;
    NUM_Bit_Onewire = 0U;
    Octet_data_Onewire = 0U;
    MAE_Onewire_It = OW_IT_RECEPTION;
    motif_lecture();
}

/* MAE 2 : gestion du badge dans le main, aucun while d'attente. */
static uint32_t debut_transaction;
void Gestion_Badge(void)
{
    if (MAE_Onewire_Badge != BADGE_REPOS &&
        (uint32_t)(temps_ms - debut_transaction) >= TIMEOUT_TRANSACTION_MS) {
        arreter_motif();
        MAE_Onewire_It = OW_IT_REPOS;
        MAE_Onewire_Badge = BADGE_REPOS;
        erreur_bus("Timeout TIM3");
        return;
    }
    switch (MAE_Onewire_Badge) {
    case BADGE_REPOS:
        if (!prendre_demande_badge()) break;
        nombre_interrogations++;
        if (GPIO_ReadPin(GPIOB, 4U) == GPIO_LOW) {
            erreur_bus("DQ bas avant reset"); break;
        }
        debut_transaction = temps_ms;
        MAE_Onewire_Badge = BADGE_ATTENTE_RESET;
        RESET_ONEWIRE_NB();
        break;
    case BADGE_ATTENTE_RESET:
        if (!(Status_Onewire & FLAG_Fin_Motif)) break;
        if (Status_Onewire & FLAG_IButton_Present) {
            MAE_Onewire_Badge = BADGE_ATTENTE_ENVOI;
            ENVOI_OCTET_ONEWIRE_NB(OW_READ_ROM);
        } else {
            if (!diag_reset_end) erreur_bus("DQ bas apres reset");
            else badge_absent();
            MAE_Onewire_Badge = BADGE_REPOS;
        }
        break;
    case BADGE_ATTENTE_ENVOI:
        if (!(Status_Onewire & FLAG_Octet_Transmis)) break;
        index_rom = 0U;
        MAE_Onewire_Badge = BADGE_ATTENTE_RECEPTION;
        LECTURE_OCTET_ONEWIRE_NB();
        break;
    case BADGE_ATTENTE_RECEPTION:
        if (!(Status_Onewire & FLAG_Octet_Recu)) break;
        badge_rom[index_rom++] = Octet_data_Onewire;
        if (index_rom < OW_ROM_SIZE) LECTURE_OCTET_ONEWIRE_NB();
        else {
            verifier_rom();
            MAE_Onewire_Badge = BADGE_REPOS;
        }
        break;
    }
}

int main(void)
{
    bool materiel_ok = init_materiel();
    bool pret = false;
    if (!materiel_ok) { LED_Rouge(1U); Serial_Println("Erreur initialisation"); }
    else Serial_Println("TP3 NON BLOQUANT - %u Hz", (unsigned)FREQUENCE_BADGE_HZ);

    while (1) {
        Serial_Service();
        if (materiel_ok) {
            if (!pret) {
                if (Test_LED_NB()) { pret = true; relancer_tempo_badge(); }
            } else {
                Gestion_Badge();
                envoyer_badge_si_vu();
                /* Autres taches non bloquantes du projet ici. */
            }
        }
    }
}

#else /* NON_BLOQUANT == 0 */
/* ===============================================================
 * PARTIE 2 : VERSION BLOQUANTE
 * Chaque motif attend le semaphore leve par TIM3_CH3.
 * =============================================================== */
/*
 * Envoie un caractère sur USART2
 */
void Serial_WriteChar(char c)
{
	/* Attendre que le registre de transmission soit vide */
	while (!(USART2->SR & USART_SR_TXE))
	{
	}

	/* Envoyer le caractère */
	USART2->DR = (uint8_t)c;
}

/*
 * Envoie une chaîne de caractères
 */
void Serial_WriteString(const char *str)
{
	while (*str != '\0')
	{
		Serial_WriteChar(*str);
		str++;
	}
}

static void delay_ms(uint32_t ms)
{
    uint32_t depart = temps_ms;
    while ((uint32_t)(temps_ms - depart) < ms) { }
}

/* Test execute une seule fois au demarrage, avant la lecture du badge. */
void Test_LED(void)
{
    LED_Rouge(0U);
    LED_Verte(0U);

    Serial_Println("Test LED rouge (PB0)");
    LED_Rouge(1U);
    delay_ms(500U);
    LED_Rouge(0U);
    delay_ms(200U);

    Serial_Println("Test LED verte (PB1)");
    LED_Verte(1U);
    delay_ms(500U);
    LED_Verte(0U);
    delay_ms(200U);

    Serial_Println("Fin du test LED");
}

static volatile uint16_t motif_sample_time;
static volatile uint8_t motif_dq_fin;
static bool erreur_timeout;
static uint32_t debut_transaction;
static bool transaction_en_cours;

/* Partie 2.3 : interruption simple, sans machine a etats. */
void TIM3_IRQHandler(void)
{
    if ((TIM3->SR & TIM_SR_CC2IF) && (TIM3->DIER & TIM_DIER_CC2IE)) {
        etat_one_wire = (uint8_t)((GPIOB->IDR >> 4) & 1U);
        motif_sample_time = (uint16_t)TIM3->CNT;
        TIM3->SR = (uint16_t)~TIM_SR_CC2IF;
    }
    if ((TIM3->SR & TIM_SR_CC3IF) && (TIM3->DIER & TIM_DIER_CC3IE)) {
        TIM3->CR1 &= ~TIM_CR1_CEN;
        TIM3->DIER = 0U;
        TIM3->SR = (uint16_t)~TIM_SR_CC3IF;
        motif_dq_fin = (uint8_t)((GPIOB->IDR >> 4) & 1U);
        TIM3->CCMR1 = OC1(FORCE_ACTIF) | OC2(FORCE_INACTIF);
        Status_Onewire |= FLAG_Fin_Motif;
        motif_one_wire_fini = 1U; /* Semaphore pour debloquer le main. */
    }
}

/* ATTENTE BLOQUANTE : le main ne continue pas avant la fin du motif.
 * Timeout de securite : 5 ms par motif ; 50 ms par transaction. */
static bool attendre_fin_motif(void)
{
    uint32_t debut = temps_ms;
    while (!motif_one_wire_fini) {
        if ((uint32_t)(temps_ms - debut) >= 5U ||
            (transaction_en_cours && (uint32_t)(temps_ms - debut_transaction) >= TIMEOUT_TRANSACTION_MS)) {
            arreter_motif();
            erreur_timeout = true;
            return false;
        }
    }
    return true;
}

/* Les cinq fonctions demandees page 4 du TP. */
void RESET_ONEWIRE(void)
{
    erreur_timeout = false;
    debut_transaction = temps_ms;
    Status_Onewire = 0U;
    motif_reset();
    if (!attendre_fin_motif()) return;
    diag_reset_cnt = motif_sample_time;
    diag_reset_sample = etat_one_wire;
    diag_reset_end = motif_dq_fin;
    if (etat_one_wire == 0U && motif_dq_fin == 1U)
        Status_Onewire |= FLAG_IButton_Present;
}

void ENVOI_BIT_ONEWIRE(unsigned char bit_a_envoyer)
{
    if (erreur_timeout) return;
    motif_ecriture(bit_a_envoyer & 1U);
    (void)attendre_fin_motif();
}

unsigned char LECTURE_BIT_ONEWIRE(void)
{
    if (erreur_timeout) return 0U;
    motif_lecture();
    if (!attendre_fin_motif()) return 0U;
    return etat_one_wire;
}

void ENVOI_OCTET_ONEWIRE(unsigned char octet)
{
    uint8_t bit;
    Status_Onewire &= (uint8_t)~FLAG_Octet_Transmis;
    for (bit = 0U; bit < 8U && !erreur_timeout; ++bit)
        ENVOI_BIT_ONEWIRE((unsigned char)((octet >> bit) & 1U));
    if (!erreur_timeout) Status_Onewire |= FLAG_Octet_Transmis;
}

/* Index utilise uniquement pour conserver les diagnostics du dernier ROM. */
static uint8_t index_rom;
unsigned char LECTURE_OCTET_ONEWIRE(void)
{
    uint8_t bit, valeur, octet = 0U;
    Status_Onewire &= (uint8_t)~FLAG_Octet_Recu;
    for (bit = 0U; bit < 8U && !erreur_timeout; ++bit) {
        valeur = LECTURE_BIT_ONEWIRE();
        if (erreur_timeout) break;
        octet |= (uint8_t)(valeur << bit);
        if (index_rom < OW_ROM_SIZE) {
            diag_read_cnt[index_rom][bit] = motif_sample_time;
            diag_read_sample[index_rom][bit] = valeur;
            diag_read_end[index_rom][bit] = motif_dq_fin;
        }
    }
    if (!erreur_timeout) Status_Onewire |= FLAG_Octet_Recu;
    return octet;
}

void Gestion_Badge(void)
{
    if (!prendre_demande_badge()) return;
    nombre_interrogations++;
    if (GPIO_ReadPin(GPIOB, 4U) == GPIO_LOW) {
        erreur_bus("DQ bas avant reset"); return;
    }
    transaction_en_cours = true;
    RESET_ONEWIRE();
    if (erreur_timeout) { transaction_en_cours = false; erreur_bus("Timeout TIM3"); return; }
    if (!(Status_Onewire & FLAG_IButton_Present)) {
        transaction_en_cours = false;
        if (!diag_reset_end) erreur_bus("DQ bas apres reset");
        else badge_absent();
        return;
    }
    ENVOI_OCTET_ONEWIRE(OW_READ_ROM);
    for (index_rom = 0U; index_rom < OW_ROM_SIZE && !erreur_timeout; ++index_rom)
        badge_rom[index_rom] = LECTURE_OCTET_ONEWIRE();
    if (erreur_timeout) { transaction_en_cours = false; erreur_bus("Timeout TIM3"); return; }
    transaction_en_cours = false;
    verifier_rom();
}

int main(void)
{
    if (!init_materiel()) {
        Serial_Println("Erreur initialisation"); LED_Rouge(1U);
        while (1) { }
    }
    Serial_Println("TP3 BLOQUANT - %u Hz", (unsigned)FREQUENCE_BADGE_HZ);
    Test_LED();
    relancer_tempo_badge();

    while (1) {
#if TEST_MOTIF_BLOQUANT == 0
        Gestion_Badge();
        envoyer_badge_si_vu();
#else
        /* Partie 2.4 : pour observer chaque motif sur l'analyseur logique.
         * Debrancher le badge pour les tests 2, 3 et 4. */
        erreur_timeout = false;
        debut_transaction = temps_ms;
#if TEST_MOTIF_BLOQUANT == 1
        RESET_ONEWIRE();
        LED_Carte((Status_Onewire & FLAG_IButton_Present) != 0U);
#elif TEST_MOTIF_BLOQUANT == 2
        ENVOI_BIT_ONEWIRE(1U);
#elif TEST_MOTIF_BLOQUANT == 3
        ENVOI_BIT_ONEWIRE(0U);
#elif TEST_MOTIF_BLOQUANT == 4
        (void)LECTURE_BIT_ONEWIRE();
#endif
        if (erreur_timeout) LED_Rouge(1U);
        delay_ms(1U);
#endif
    }
}
#endif /* NON_BLOQUANT */

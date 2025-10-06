#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>     // Para usleep
#include <fcntl.h>      
#include <string.h>     // Para snprintf e strerror
#include <errno.h>      // Para tratamento de erros
#include <stdint.h>     // Para tipos de inteiros fixos

// --- 1. CONFIGURAÇÕES DE HARDWARE (VERIFIQUE ESTES VALORES NA SUA PLACA!) ---
// Os numeros GPIO (131/130) e o caminho PWM sao exemplos tipicos.
#define LED1_PIN 131        // Ex: GPIOE3 (LED Verde) - ON quando <= 90 graus
#define LED2_PIN 130        // Ex: GPIOE2 (LED Amarelo) - ON quando > 90 graus
#define PWM_CHANNEL_NUMBER 0 
#define PWM_CHIP_PATH "/sys/class/pwm/pwmchip0" 

// --- 2. PARÂMETROS DO SERVO (AJUSTADOS PARA CALIBRAÇÃO) ---
#define PWM_PERIOD_NS 20000000      // Periodo total (20 ms)

// VALORES AJUSTADOS PARA MAIOR GAMA DE ROTAÇÃO (MAIS COMUM EM MINI SERVOS)
#define DUTY_MIN_NS   500000        // NOVO MÍNIMO: 0.5 ms (Atingir 0 graus)
#define DUTY_MAX_NS   2500000       // NOVO MÁXIMO: 2.5 ms (Atingir 180 graus)

#define ANGLE_RANGE   180
// Recalculo do passo com a nova faixa: (2.500.000 - 500.000) / 180 = 1.000.000 / 180 ≈ 11111 ns/grau
#define PWM_STEP_NS   ((DUTY_MAX_NS - DUTY_MIN_NS) / ANGLE_RANGE) 

// DELAY MAIS SEGURO: 10ms por passo.
#define SMOOTH_DELAY_US 10000

// --- FUNÇÕES AUXILIARES ---

// Funcao para escrever uma string em um arquivo de sysfs.
int write_sysfs_file(const char *filepath, const char *value) {
    FILE *file = fopen(filepath, "w");
    if (file == NULL) {
        if (errno != EBUSY) { // Ignora se o pino ja estiver ocupado/exportado
            fprintf(stderr, "ERRO: Nao foi possivel abrir %s (Valor: %s): %s\n", filepath, value, strerror(errno));
            return 1;
        }
    } else {
        fprintf(file, "%s", value);
        fclose(file);
    }
    return 0;
}

// Funcao para escrever um valor numerico em um arquivo de sysfs.
int write_sysfs_value(const char *filepath, int value) {
    char buffer[32];
    snprintf(buffer, sizeof(buffer), "%d", value);
    return write_sysfs_file(filepath, buffer);
}

// Configura o pino GPIO (export e direcao 'out'). (Implementa o requisito 2)
int setup_gpio(int pin) {
    char path[128];
    char pin_str[16];
    
    snprintf(pin_str, sizeof(pin_str), "%d", pin);

    write_sysfs_file("/sys/class/gpio/export", pin_str);
    usleep(100000); // Espera para o kernel criar os arquivos

    snprintf(path, sizeof(path), "/sys/class/gpio/gpio%d/direction", pin);
    if (write_sysfs_file(path, "out") != 0) {
        fprintf(stderr, "ERRO: Falha ao definir direcao OUT para GPIO %d.\n", pin);
        return 1;
    }
    return 0;
}

// Desexporta o pino GPIO.
void cleanup_gpio(int pin) {
    char pin_str[16];
    snprintf(pin_str, sizeof(pin_str), "%d", pin);
    write_sysfs_file("/sys/class/gpio/unexport", pin_str);
}


// --- FUNÇÃO PRINCIPAL ---

int main() {
    char path_pwm_duty[128];
    char path_led1[128], path_led2[128];
    long current_duty;
    int angle;

    printf("--- Iniciando Controlador de Servo e LEDs ---\n");

    // Inicialização de GPIOs
    if (setup_gpio(LED1_PIN) != 0 || setup_gpio(LED2_PIN) != 0) return 1;

    // Monta caminhos para os arquivos de valor (Controle de LEDs)
    snprintf(path_led1, sizeof(path_led1), "/sys/class/gpio/gpio%d/value", LED1_PIN);
    snprintf(path_led2, sizeof(path_led2), "/sys/class/gpio/gpio%d/value", LED2_PIN);

    // Configura o PWM (Implementa o requisito 1)
    snprintf(path_pwm_duty, sizeof(path_pwm_duty), "%s/pwm%d/duty_cycle", PWM_CHIP_PATH, PWM_CHANNEL_NUMBER);

    // Exporta e configura o PWM
    write_sysfs_value(PWM_CHIP_PATH "/export", PWM_CHANNEL_NUMBER);
    usleep(100000);

    // 3. Define a frequência (Periodo de 20ms)
    if (write_sysfs_value(PWM_CHIP_PATH "/pwm0/period", PWM_PERIOD_NS) != 0) {
        fprintf(stderr, "ERRO: Falha ao definir o Periodo do PWM.\n"); goto cleanup;
    }

    // Habilita o PWM
    if (write_sysfs_file(PWM_CHIP_PATH "/pwm0/enable", "1") != 0) {
        fprintf(stderr, "ERRO: Falha ao habilitar o PWM.\n"); goto cleanup;
    }
    
    printf("PWM ativado. Iniciando varredura 0 a 180 graus.\n");

    // --- 6. Loop Indefinido (Sweep Angular) ---
    while (1) {
        
        // 4. INCREMENTA: 0° a 180°
        for (angle = 0; angle <= ANGLE_RANGE; angle++) {
            current_duty = DUTY_MIN_NS + (long)angle * PWM_STEP_NS;
            
            // 7. & 8. Controlo de LED
            if (angle <= 90) {
                // LED 1 (Verde) ON (<= 90°), LED 2 (Amarelo) OFF
                write_sysfs_file(path_led1, "1"); 
                write_sysfs_file(path_led2, "0"); 
            } else {
                // LED 1 (Verde) OFF, LED 2 (Amarelo) ON (> 90°)
                write_sysfs_file(path_led1, "0"); 
                write_sysfs_file(path_led2, "1"); 
            }
            
            // Atribui o Duty Cycle (Controla o Ângulo)
            write_sysfs_value(path_pwm_duty, current_duty);
            
            usleep(SMOOTH_DELAY_US); 
        }

        // 5. DECREMENTA: 180° a 0°
        for (angle = ANGLE_RANGE; angle >= 0; angle--) {
            current_duty = DUTY_MIN_NS + (long)angle * PWM_STEP_NS;
            
            // 7. & 8. Controlo de LED
            if (angle <= 90) {
                write_sysfs_file(path_led1, "1");
                write_sysfs_file(path_led2, "0");
            } else {
                write_sysfs_file(path_led1, "0");
                write_sysfs_file(path_led2, "1");
            }
            
            write_sysfs_value(path_pwm_duty, current_duty);
            
            usleep(SMOOTH_DELAY_US); 
        }
    }
    
// --- LIMPEZA ---
cleanup:
    printf("\nLimpando GPIOs e desligando PWM...\n");
    write_sysfs_file(PWM_CHIP_PATH "/pwm0/enable", "0");
    write_sysfs_value(PWM_CHIP_PATH "/unexport", PWM_CHANNEL_NUMBER);
    cleanup_gpio(LED1_PIN);
    cleanup_gpio(LED2_PIN);

    return 0;
}
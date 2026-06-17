#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <windows.h>

typedef enum {
    VERDE,
    AMARELO,
    VERMELHO,
    ENCERRADO
} Cor;

#define TAMANHO_FILA_CORES 16

typedef struct {
    /*
     * Fila circular usada para nao perder mudancas de cor quando o produtor
     * publica eventos antes de o painel consumir o anterior.
     */
    Cor fila_cores[TAMANHO_FILA_CORES];
    int inicio_fila;
    int quantidade_cores;
    CRITICAL_SECTION lock;
    CONDITION_VARIABLE condicao_tem_dados;
    CONDITION_VARIABLE condicao_tem_espaco;
} Semaforo;

typedef struct {
    Semaforo *semaforo;
    int tempo_verde;
    DWORD tempo_amarelo_ms;
    int tempo_vermelho;
    int ciclos;
} Configuracao;

/*
 * Inicializa a estrutura compartilhada entre as threads.
 * O mutex protege o estado do semaforo e a condicao faz o papel de wait/notify.
 */
void inicializar_semaforo(Semaforo *semaforo) {
    semaforo->inicio_fila = 0;
    semaforo->quantidade_cores = 0;
    InitializeCriticalSection(&semaforo->lock);
    InitializeConditionVariable(&semaforo->condicao_tem_dados);
    InitializeConditionVariable(&semaforo->condicao_tem_espaco);
}

/*
 * Libera os recursos usados para sincronizacao.
 */
void destruir_semaforo(Semaforo *semaforo) {
    DeleteCriticalSection(&semaforo->lock);
}

/*
 * Atualiza a cor e acorda a thread que estiver bloqueada aguardando nova mudanca.
 * WakeConditionVariable() faz aqui o papel do notify().
 */
void notify(Semaforo *semaforo, Cor nova_cor) {
    EnterCriticalSection(&semaforo->lock);

    /*
     * Se a fila encher, o produtor espera ate que o consumidor libere espaco.
     */
    while (semaforo->quantidade_cores == TAMANHO_FILA_CORES) {
        SleepConditionVariableCS(&semaforo->condicao_tem_espaco, &semaforo->lock, INFINITE);
    }

    /*
     * O novo estado entra no fim logico da fila circular.
     */
    int fim_fila = (semaforo->inicio_fila + semaforo->quantidade_cores) % TAMANHO_FILA_CORES;
    semaforo->fila_cores[fim_fila] = nova_cor;
    semaforo->quantidade_cores++;

    /*
     * Avisa que agora existe pelo menos um evento disponivel para consumo.
     */
    WakeConditionVariable(&semaforo->condicao_tem_dados);
    LeaveCriticalSection(&semaforo->lock);
}

/*
 * Bloqueia a thread consumidora ate que uma nova cor seja publicada.
 * SleepConditionVariableCS() faz aqui o papel do wait().
 */
Cor wait(Semaforo *semaforo) {
    EnterCriticalSection(&semaforo->lock);

    /*
     * O painel dorme enquanto nao houver nenhuma mudanca de cor na fila.
     */
    while (semaforo->quantidade_cores == 0) {
        SleepConditionVariableCS(&semaforo->condicao_tem_dados, &semaforo->lock, INFINITE);
    }

    /*
     * Consome o evento mais antigo para preservar a ordem das transicoes.
     */
    Cor cor = semaforo->fila_cores[semaforo->inicio_fila];
    semaforo->inicio_fila = (semaforo->inicio_fila + 1) % TAMANHO_FILA_CORES;
    semaforo->quantidade_cores--;

    /*
     * Depois de consumir, pode haver espaco para o produtor continuar.
     */
    WakeConditionVariable(&semaforo->condicao_tem_espaco);
    LeaveCriticalSection(&semaforo->lock);
    return cor;
}

/*
 * Traduz o enum para texto para facilitar a exibicao da simulacao.
 */
const char *nome_da_cor(Cor cor) {
    switch (cor) {
        case VERDE:
            return "VERDE";
        case AMARELO:
            return "AMARELO";
        case VERMELHO:
            return "VERMELHO";
        case ENCERRADO:
            return "ENCERRADO";
        default:
            return "DESCONHECIDA";
    }
}

/*
 * Thread responsavel por controlar o ciclo do semaforo.
 * Verde fica por X segundos, amarelo rapidamente e vermelho por Y segundos.
 */
DWORD WINAPI controlador(LPVOID argumento) {
    Configuracao *config = (Configuracao *)argumento;

    /*
     * Cada iteracao publica as tres fases do semaforo com seus respectivos tempos.
     */
    for (int i = 0; i < config->ciclos; i++) {
        notify(config->semaforo, VERDE);
        Sleep(config->tempo_verde * 1000U);

        notify(config->semaforo, AMARELO);
        Sleep(config->tempo_amarelo_ms);

        notify(config->semaforo, VERMELHO);
        Sleep(config->tempo_vermelho * 1000U);
    }

    notify(config->semaforo, ENCERRADO);
    return 0;
}

/*
 * Thread que aguarda as notificacoes do semaforo e exibe cada nova cor.
 */
DWORD WINAPI painel(LPVOID argumento) {
    Semaforo *semaforo = (Semaforo *)argumento;

    while (true) {
        Cor cor = wait(semaforo);

        if (cor == ENCERRADO) {
            printf("Simulacao encerrada.\n");
            break;
        }

        printf("Semaforo na cor: %s\n", nome_da_cor(cor));
    }

    return 0;
}

int main(void) {
    Semaforo semaforo;
    HANDLE thread_controlador;
    HANDLE thread_painel;

    /*
     * Valores menores deixam a simulacao rapida para testes.
     */
    Configuracao config = {
        .semaforo = &semaforo,
        .tempo_verde = 1,
        .tempo_amarelo_ms = 500,
        .tempo_vermelho = 1,
        .ciclos = 3
    };

    /*
     * Prepara o estado inicial e inicia as duas threads da simulacao.
     */
    inicializar_semaforo(&semaforo);

    /*
     * O painel comeca primeiro para garantir que ja exista um consumidor
     * pronto para receber os eventos produzidos pela thread controladora.
     */
    thread_painel = CreateThread(NULL, 0, painel, &semaforo, 0, NULL);
    if (thread_painel == NULL) {
        fprintf(stderr, "Erro ao criar a thread do painel.\n");
        destruir_semaforo(&semaforo);
        return EXIT_FAILURE;
    }

    thread_controlador = CreateThread(NULL, 0, controlador, &config, 0, NULL);
    if (thread_controlador == NULL) {
        fprintf(stderr, "Erro ao criar a thread controladora.\n");
        WaitForSingleObject(thread_painel, INFINITE);
        CloseHandle(thread_painel);
        destruir_semaforo(&semaforo);
        return EXIT_FAILURE;
    }

    /*
     * Aguarda o termino das threads antes de finalizar o programa.
     */
    WaitForSingleObject(thread_controlador, INFINITE);
    WaitForSingleObject(thread_painel, INFINITE);

    CloseHandle(thread_controlador);
    CloseHandle(thread_painel);

    destruir_semaforo(&semaforo);
    return EXIT_SUCCESS;
}
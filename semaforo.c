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

typedef struct {
    Cor cor_atual;
    bool houve_mudanca;
    CRITICAL_SECTION lock;
    CONDITION_VARIABLE condicao;
} Semaforo;

typedef struct {
    Semaforo *semaforo;
    int tempo_verde;
    int tempo_vermelho;
    int ciclos;
} Configuracao;

/*
 * Inicializa a estrutura compartilhada entre as threads.
 * O mutex protege o estado do semaforo e a condicao faz o papel de wait/notify.
 */
void inicializar_semaforo(Semaforo *semaforo) {
    semaforo->cor_atual = VERMELHO;
    semaforo->houve_mudanca = false;
    InitializeCriticalSection(&semaforo->lock);
    InitializeConditionVariable(&semaforo->condicao);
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
    semaforo->cor_atual = nova_cor;
    semaforo->houve_mudanca = true;
    WakeConditionVariable(&semaforo->condicao);
    LeaveCriticalSection(&semaforo->lock);
}

/*
 * Bloqueia a thread consumidora ate que uma nova cor seja publicada.
 * SleepConditionVariableCS() faz aqui o papel do wait().
 */
Cor wait(Semaforo *semaforo) {
    EnterCriticalSection(&semaforo->lock);

    while (!semaforo->houve_mudanca) {
        SleepConditionVariableCS(&semaforo->condicao, &semaforo->lock, INFINITE);
    }

    semaforo->houve_mudanca = false;
    Cor cor = semaforo->cor_atual;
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

    for (int i = 0; i < config->ciclos; i++) {
        notify(config->semaforo, VERDE);
        Sleep(config->tempo_verde * 1000U);

        notify(config->semaforo, AMARELO);
        Sleep(1500U);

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

    Configuracao config = {
        .semaforo = &semaforo,
        .tempo_verde = 5,
        .tempo_vermelho = 4,
        .ciclos = 3
    };

    /*
     * Prepara o estado inicial e inicia as duas threads da simulacao.
     */
    inicializar_semaforo(&semaforo);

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
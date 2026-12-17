/*
 * threads.c — threads: o que compartilham, quanto custam e para que servem (Prática 2)
 *
 * Compilar:  gcc -Wall -Wextra -O2 -pthread -o threads threads.c
 *
 * Uso:       ./threads                          lista os comandos
 *            ./threads MATRICULA                mostra os SEUS parâmetros
 *            ./threads MATRICULA compartilhado  threads somam numa variável global e numa local
 *            ./threads MATRICULA custo          compara criar processos e criar threads
 *            ./threads MATRICULA paralelo       divide uma soma entre threads e mede a aceleração
 *            ./threads MATRICULA perguntas      sorteia as 2 perguntas do seu vídeo
 *            ./threads MATRICULA desafio        sorteia o desafio do vídeo
 *
 * Opções:    --threads=T   (compartilhado, paralelo) número de threads
 *            --pausa       (compartilhado) as threads ficam vivas 30 s para você olhar /proc
 *            --mib=M       (custo) antes de medir, o processo aloca e escreve M MiB
 */
#define _GNU_SOURCE
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define MAX_THREADS 16

/* ---------- parâmetros individuais, gerados a partir da matrícula ---------- */

static unsigned long long semente;

static unsigned long long hash_matricula(const char *m) {
    unsigned long long h = 1469598103934665603ULL;          /* FNV-1a 64 bits */
    for (; *m; m++) { h ^= (unsigned char)*m; h *= 1099511628211ULL; }
    return h;
}

static int sorteia(int min, int max) {                      /* xorshift64 */
    semente ^= semente << 13; semente ^= semente >> 7; semente ^= semente << 17;
    return min + (int)(semente % (unsigned long long)(max - min + 1));
}

typedef struct {
    int nthreads;    /* threads do modo compartilhado                     */
    int k;           /* quanto cada thread soma (compartilhado)           */
    int criacoes;    /* criações de cada tipo (custo)                     */
    int tpar;        /* threads do modo paralelo                          */
    long milhoes;    /* elementos do modo paralelo, em milhões            */
    unsigned conferencia;
} Param;

static Param gera_param(const char *mat) {
    Param p;
    unsigned long long h = hash_matricula(mat);
    semente = h ? h : 1;
    p.nthreads = sorteia(3, 6);
    p.k = sorteia(2, 9);
    p.criacoes = sorteia(2, 6) * 500;
    p.tpar = sorteia(2, 4);
    p.milhoes = sorteia(20, 60) * 10;
    p.conferencia = (unsigned)(h >> 48);
    return p;
}

/* ---------- opções ---------- */

static int op_threads = 0, op_pausa = 0, op_mib = 0;

static double agora_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static int cpus_usaveis(void) {                /* CPUs em que este processo pode rodar */
    cpu_set_t c;
    if (sched_getaffinity(0, sizeof c, &c) < 0) return (int)sysconf(_SC_NPROCESSORS_ONLN);
    return CPU_COUNT(&c);
}

/* ---------- 1. compartilhado: o que é de todas e o que é de cada uma ---------- */

static int global = 0;                  /* uma variável só, no processo  */
static int soma_k;                      /* quanto cada thread soma       */
static int heap_usado[MAX_THREADS + 1]; /* quem já escreveu no seu lugar */
static pthread_barrier_t largada;       /* todas começam juntas          */

static void *trabalho(void *arg) {
    pthread_barrier_wait(&largada);     /* espera a main criar todas     */
    int id = *(int *)arg;               /* qual thread sou eu            */
    int local = id * 100;               /* variável local: fica na pilha */

    usleep(150000 * (useconds_t)id);    /* cada uma espera a sua vez: 0, 1, 2... */
    global += soma_k;
    local += soma_k;
    if (id >= 0 && id <= MAX_THREADS) heap_usado[id]++;

    printf("  thread %d | PID %d  TID %d | &global %p = %3d | &local %p = %4d\n",
           id, (int)getpid(), (int)gettid(), (void *)&global, global, (void *)&local, local);
    if (op_pausa) sleep(30);
    return NULL;
}

static void compartilhado(const Param *p) {
    int n = op_threads > 0 ? op_threads : p->nthreads;
    if (n > MAX_THREADS) n = MAX_THREADS;
    soma_k = p->k;
    pthread_t t[MAX_THREADS];
    int ids[MAX_THREADS];

    printf("\n%d threads; cada uma soma %d em global (começa em 0) e em local (começa em id*100).\n", n, p->k);
    printf("  main     | PID %d  TID %d | &global %p\n", (int)getpid(), (int)gettid(), (void *)&global);
    if (op_pausa) printf("  (as threads ficam vivas 30 s: olhe /proc/%d/task)\n", (int)getpid());
    pthread_barrier_init(&largada, NULL, (unsigned)n + 1);

    for (int i = 0; i < n; i++) {
        ids[i] = i;
        if (pthread_create(&t[i], NULL, trabalho, &ids[i]) != 0) { perror("pthread_create"); exit(1); }
    }
    pthread_barrier_wait(&largada);     /* libera todas de uma vez       */
    for (int i = 0; i < n; i++)
        pthread_join(t[i], NULL);
    pthread_barrier_destroy(&largada);

    printf("  main     | todas terminaram. global = %d\n", global);
    printf("  threads que rodaram com cada id:");
    for (int i = 0; i <= MAX_THREADS; i++)
        if (heap_usado[i]) printf("  id %d: %d", i, heap_usado[i]);
    printf("\n");
}

/* ---------- 2. custo: criar processo x criar thread ---------- */

static void *vazia(void *arg) { return arg; }

static void custo(const Param *p) {
    int n = p->criacoes;
    char *lastro = NULL;
    if (op_mib > 0) {
        n = 200;                        /* com memória extra o fork fica lento: menos criações */
        lastro = malloc((size_t)op_mib << 20);
        if (!lastro) { perror("malloc"); exit(1); }
        memset(lastro, 1, (size_t)op_mib << 20);   /* escreve de verdade em cada página */
    }
    printf("\n%d criações de cada; memória extra escrita: %d MiB\n", n, op_mib);

    double t0 = agora_ms();
    for (int i = 0; i < n; i++) {
        pid_t f = fork();
        if (f < 0) { perror("fork"); exit(1); }
        if (f == 0) _exit(0);
        waitpid(f, NULL, 0);
    }
    double tp = agora_ms() - t0;

    t0 = agora_ms();
    for (int i = 0; i < n; i++) {
        pthread_t t;
        if (pthread_create(&t, NULL, vazia, NULL) != 0) { perror("pthread_create"); exit(1); }
        pthread_join(t, NULL);
    }
    double tt = agora_ms() - t0;

    printf("  processo (fork + waitpid)        : %8.1f ms no total | %7.1f us por criação\n", tp, tp * 1000 / n);
    printf("  thread   (pthread_create + join) : %8.1f ms no total | %7.1f us por criação\n", tt, tt * 1000 / n);
    printf("  processo / thread = %.1f vezes\n", tp / tt);
    free(lastro);
}

/* ---------- 3. paralelo: dividir um cálculo entre threads ---------- */

typedef struct { int id; long ini, fim; long long soma; } Parte;

static void *soma_parte(void *arg) {
    Parte *pt = arg;
    long long s = 0;
    for (long i = pt->ini; i < pt->fim; i++)
        s += i % 1000;                  /* cada elemento vale i mod 1000 */
    pt->soma = s;                       /* cada thread escreve só na SUA parte */
    return NULL;
}

/* Soma i % 1000 para i = 0 .. n-1 usando nt threads. Devolve o tempo em ms. */
static double soma_com_threads(long n, int nt, long long *total) {
    pthread_t t[MAX_THREADS];
    Parte pt[MAX_THREADS];
    long fatia = n / nt;

    double t0 = agora_ms();
    for (int i = 0; i < nt; i++) {
        pt[i].id = i;
        pt[i].ini = i * fatia;
        pt[i].fim = (i == nt - 1) ? n : (i + 1) * fatia;   /* a última leva o resto */
        pt[i].soma = 0;
        if (pthread_create(&t[i], NULL, soma_parte, &pt[i]) != 0) { perror("pthread_create"); exit(1); }
    }
    *total = 0;
    for (int i = 0; i < nt; i++) { pthread_join(t[i], NULL); *total += pt[i].soma; }
    return agora_ms() - t0;
}

static void paralelo(const Param *p) {
    int nt = op_threads > 0 ? op_threads : p->tpar;
    if (nt > MAX_THREADS) nt = MAX_THREADS;
    long n = p->milhoes * 1000000L;
    long long s1, sn;

    printf("\nSoma de i %% 1000 para i = 0 .. %ld (%ld milhões de elementos)\n", n - 1, p->milhoes);
    double t1 = soma_com_threads(n, 1, &s1);
    printf("  1 thread  : soma = %lld   tempo = %7.1f ms\n", s1, t1);
    double tn = soma_com_threads(n, nt, &sn);
    printf("  %d threads : soma = %lld   tempo = %7.1f ms\n", nt, sn, tn);
    printf("  aceleração (tempo com 1 / tempo com %d) = %.2f   |   CPUs usáveis: %d\n", nt, t1 / tn, cpus_usaveis());
}

/* ---------- perguntas e desafio do vídeo ---------- */

static const char *PERGUNTAS[] = {
    "Mostre no SEU código o pthread_create do modo compartilhado. Que argumento o código "
    "original passava, e por que algumas threads imprimiam o id errado ou repetido?",
    "No modo compartilhado, &global foi igual em todas as threads e &local não. Mostre as "
    "duas variáveis no código e explique com os seus valores impressos.",
    "Mostre onde o programa imprime PID e TID. Por que o PID é o mesmo em todas as threads? "
    "Quantas entradas você viu em /proc/PID/task, e por quê?",
    "Mostre como o modo paralelo divide o trabalho entre as threads (ini e fim). Que "
    "aceleração você mediu, com quantas CPUs, e por que ela não passa do número de CPUs?",
    "Mostre o que você acrescentou no modo paralelo. O que o código original mostrava, e por "
    "que a main não pode somar as partes antes de as threads terminarem?",
    "Use a sua medição do modo custo: quantas vezes criar um processo foi mais caro que criar "
    "uma thread? O que o fork precisa fazer que o pthread_create não precisa?",
};
#define NPERG (int)(sizeof PERGUNTAS / sizeof PERGUNTAS[0])

static void perguntas(const char *mat) {
    unsigned long long h = hash_matricula(mat);
    static const int outras[] = { 1, 2, 3, 5 };   /* perguntas que não são sobre os defeitos */
    int a = (h % 2) == 0 ? 0 : 4;                 /* uma sobre um dos dois defeitos */
    int b = outras[(h / 7) % 4];
    printf("\nPerguntas do seu vídeo (responda com o código aberto na tela, apontando as linhas):\n");
    printf("  %d) %s\n", a + 1, PERGUNTAS[a]);
    printf("  %d) %s\n", b + 1, PERGUNTAS[b]);
}

static void desafio(const Param *p) {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    semente = ((unsigned long long)ts.tv_sec * 1000003ULL) ^ ((unsigned long long)ts.tv_nsec * 2654435761ULL)
              ^ ((unsigned long long)getpid() * 40503ULL) ^ 0x9E3779B97F4A7C15ULL;
    for (int i = 0; i < 8; i++) sorteia(0, 1);    /* mistura bem os bits antes de sortear */
    int tipo = sorteia(0, 3);
    printf("\nDESAFIO (diga sua previsão em voz alta ANTES de rodar o comando):\n  ");
    switch (tipo) {
    case 0: {
        int n = 2 * cpus_usaveis();
        if (n > MAX_THREADS) n = MAX_THREADS;
        printf("Rode o paralelo com %d threads (o dobro das CPUs que este processo pode usar).\n"
               "  Preveja a aceleração e diga por quê.\n"
               "  Comando: ./threads MATRICULA paralelo --threads=%d\n", n, n);
        break; }
    case 1: {
        int n = sorteia(3, 8);
        if (n == p->nthreads) n = n < 8 ? n + 1 : n - 1;
        printf("Rode o compartilhado com %d threads. Preveja o valor final de global e o local\n"
               "  que a última thread vai imprimir.\n"
               "  Comando: ./threads MATRICULA compartilhado --threads=%d\n", n, n);
        break; }
    case 2: {
        int mib = sorteia(2, 5) * 128;
        printf("Rode o custo com %d MiB de memória extra. Preveja: o tempo por processo sobe,\n"
               "  desce ou fica igual? E o tempo por thread?\n"
               "  Comandos: ./threads MATRICULA custo   e depois   ./threads MATRICULA custo --mib=%d\n", mib, mib);
        break; }
    default:
        printf("Rode o paralelo com todas as threads presas na MESMA CPU. Preveja a aceleração\n"
               "  e o tempo com 1 thread, comparados com a execução normal.\n"
               "  Comandos: ./threads MATRICULA paralelo   e depois   taskset -c 0 ./threads MATRICULA paralelo\n");
        break;
    }
}

/* ---------- principal ---------- */

static void uso(const char *prog) {
    printf("uso: %s MATRICULA [comando] [opções]\n\n"
           "comandos:\n"
           "  (nenhum)        mostra os seus parâmetros\n"
           "  compartilhado   threads somam numa variável global e numa local   (--threads=T --pausa)\n"
           "  custo           compara criar processos e criar threads            (--mib=M)\n"
           "  paralelo        divide uma soma entre threads e mede a aceleração  (--threads=T)\n"
           "  perguntas       sorteia as 2 perguntas do seu vídeo\n"
           "  desafio         sorteia o desafio do vídeo (muda a cada execução)\n", prog);
}

static void cabecalho(const char *mat, const Param *p) {
    char host[64] = "?", quando[32];
    time_t t = time(NULL);
    gethostname(host, sizeof host);
    strftime(quando, sizeof quando, "%Y-%m-%d %H:%M:%S", localtime(&t));
    printf("matrícula %s · conferência %04X · execução %s · host %s · pid %d · CPUs %d\n",
           mat, p->conferencia, quando, host, (int)getpid(), cpus_usaveis());
}

static void mostra_param(const Param *p) {
    printf("\nSeus parâmetros:\n");
    printf("  compartilhado : %d threads, cada uma soma %d\n", p->nthreads, p->k);
    printf("  custo         : %d criações de processo e %d de thread\n", p->criacoes, p->criacoes);
    printf("  paralelo      : %d threads, %ld milhões de elementos\n", p->tpar, p->milhoes);
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (argc < 2 || argv[1][0] == '-') { uso(argv[0]); return 1; }
    const char *mat = argv[1];
    const char *cmd = "";
    for (int i = 2; i < argc; i++) {
        if (!strcmp(argv[i], "--pausa")) op_pausa = 1;
        else if (!strncmp(argv[i], "--threads=", 10)) op_threads = atoi(argv[i] + 10);
        else if (!strncmp(argv[i], "--mib=", 6)) op_mib = atoi(argv[i] + 6);
        else if (argv[i][0] != '-') cmd = argv[i];
        else { fprintf(stderr, "opção desconhecida: %s\n\n", argv[i]); uso(argv[0]); return 1; }
    }

    Param p = gera_param(mat);
    cabecalho(mat, &p);

    if (!*cmd) { mostra_param(&p); printf("\n"); uso(argv[0]); return 0; }
    if (!strcmp(cmd, "compartilhado")) compartilhado(&p);
    else if (!strcmp(cmd, "custo")) custo(&p);
    else if (!strcmp(cmd, "paralelo")) paralelo(&p);
    else if (!strcmp(cmd, "perguntas")) perguntas(mat);
    else if (!strcmp(cmd, "desafio")) desafio(&p);
    else { fprintf(stderr, "comando desconhecido: %s\n\n", cmd); uso(argv[0]); return 1; }
    return 0;
}

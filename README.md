# Prática 2: Threads

matrícula 20241094040036 · conferência FCD9

Parâmetros: compartilhado com 6 threads somando 3 · custo com 3000 criações de cada · paralelo com 4 threads e 380 milhões de elementos.

## Comportamento esperado e programa original

| Modo | Esperado | Programa original | Onde estava o erro |
|---|---|---|---|
| compartilhado | ids de 0 a 5, `global` = 18, `local` = 3, 103, 203, 303, 403, 503 | ids errados ou repetidos | programa |
| paralelo | soma = 189810000000 com 1 e com 4 threads | soma incompleta (zero) | programa |

## Defeitos corrigidos

### 1. Endereço de `i` passado às threads

Antes (linha 118):

```c
if (pthread_create(&t[i], NULL, trabalho, &i) != 0) { perror("pthread_create"); exit(1); }
```

Depois:

```c
int ids[MAX_THREADS];   /* declarado antes do laço */
ids[i] = i;
if (pthread_create(&t[i], NULL, trabalho, &ids[i]) != 0) { perror("pthread_create"); exit(1); }
```

Conceito: threads compartilham o espaço de endereços. Todas recebiam o endereço da mesma variável `i`, que a main continuava alterando (condição de corrida). Agora cada thread tem sua posição em `ids`, que não muda e existe até o `pthread_join`.

### 2. A main não esperava as threads no paralelo

Antes (linha 198):

```c
for (int i = 0; i < nt; i++) *total += pt[i].soma;
```

Depois:

```c
for (int i = 0; i < nt; i++) { pthread_join(t[i], NULL); *total += pt[i].soma; }
```

Conceito: sincronização por junção. Criar uma thread não espera que ela termine, então a main somava as partes antes de elas serem calculadas.

## Perguntas do relatório

**1. `&global` e `&local`.** `global` existe uma única vez, na área de dados do processo, compartilhada por todas as threads, por isso o endereço é igual. Cada thread tem a sua própria pilha, onde fica a sua cópia de `local`, por isso o endereço muda.

**2. O que era passado.** O endereço de `i`, e não o seu valor. As threads só liam depois da barreira, quando o laço já tinha avançado ou terminado. Com a correção, a thread `i` lê `ids[i]`.

**3. PID e TID.** As threads pertencem ao mesmo processo, logo têm o mesmo PID. O núcleo escalona cada uma separadamente e dá um TID a cada uma. Com 6 threads, `/proc/PID/task` tem 7 entradas: a main (TID igual ao PID) e as 6 threads.

**4. Custo.** O `fork()` cria um novo processo: estrutura de controle, espaço de endereços próprio (tabelas de páginas com cópia na escrita), tabela de descritores de arquivos e tratamento de sinais. O `pthread_create()` reaproveita o que o processo já tem e cria basicamente pilha, registradores, TID e o contexto de escalonamento. Nas minhas medições, criar um processo foi 2,9, 2,4 e 2,5 vezes mais caro.

**5. Aceleração.** O ganho é limitado pelo número de CPUs: threads além dele se revezam e acrescentam custo de criação e troca de contexto. Com `taskset -c 0` há uma só CPU, então o esperado é cerca de 1. No original faltava o `pthread_join`: a main precisa dele para ler resultados já calculados. Com 16 CPUs, medi 0,96 (1 thread), 2,26 (2), 2,90 (4) e 3,61 (8), e 1,02 com taskset. Com 4 e 8 threads o ganho ficou bem abaixo do ideal mesmo havendo CPUs livres; causas prováveis são o custo de criar e esperar as threads, núcleos lógicos dividindo o mesmo núcleo físico, variação de frequência e a máquina virtual do Docker. O valor acima de 2 com duas threads vem da variação da medição de base (706 ms nessa execução, contra cerca de 575 ms nas outras).

<!-- medicoes -->

## Medições

### Custo (processo / thread)

- Medição 1: 2.9 vezes
- Medição 2: 2.4 vezes
- Medição 3: 2.5 vezes

### Aceleração (nproc = 16)

| Execução | Threads | Tempo (ms) | Aceleração |
|---|---|---|---|
| normal | 1 | 597.8 | 0.96 |
| normal | 2 | 312.1 | 2.26 |
| normal | 4 | 200.7 | 2.90 |
| normal | 8 | 156.4 | 3.61 |
| taskset -c 0 | 4 | 593.6 | 1.02 |

As listagens de `/proc` estão em [evidencias.txt](evidencias.txt).

### Antes e depois

```
# original
  thread 6 | PID 31  TID 36 | &global 0x5f90979640c8 =   3 | &local 0x7249d68d1e94 =  603
  thread 6 | PID 31  TID 33 | &global 0x5f90979640c8 =   6 | &local 0x7249d80d4e94 =  603
  thread 6 | PID 31  TID 35 | &global 0x5f90979640c8 =  12 | &local 0x7249d70d2e94 =  603
  thread 6 | PID 31  TID 34 | &global 0x5f90979640c8 =   9 | &local 0x7249d78d3e94 =  603
  thread 6 | PID 31  TID 38 | &global 0x5f90979640c8 =  15 | &local 0x7249d58cfe94 =  603
  thread 6 | PID 31  TID 37 | &global 0x5f90979640c8 =  18 | &local 0x7249d60d0e94 =  603
  threads que rodaram com cada id:  id 6: 6
  1 thread  : soma = 0   tempo =     0.2 ms
  4 threads : soma = 0   tempo =     0.6 ms

# corrigido
  thread 0 | PID 6047  TID 6049 | &global 0x62a5d75d70c8 =   3 | &local 0x7ee6a6f3be94 =    3
  thread 1 | PID 6047  TID 6050 | &global 0x62a5d75d70c8 =   6 | &local 0x7ee6a673ae94 =  103
  thread 2 | PID 6047  TID 6051 | &global 0x62a5d75d70c8 =   9 | &local 0x7ee6a5f39e94 =  203
  thread 3 | PID 6047  TID 6052 | &global 0x62a5d75d70c8 =  12 | &local 0x7ee6a5738e94 =  303
  thread 4 | PID 6047  TID 6053 | &global 0x62a5d75d70c8 =  15 | &local 0x7ee6a4f37e94 =  403
  thread 5 | PID 6047  TID 6054 | &global 0x62a5d75d70c8 =  18 | &local 0x7ee6a4736e94 =  503
  threads que rodaram com cada id:  id 0: 1  id 1: 1  id 2: 1  id 3: 1  id 4: 1  id 5: 1
  1 thread  : soma = 189810000000   tempo =   590.1 ms
  4 threads : soma = 189810000000   tempo =   223.9 ms
```

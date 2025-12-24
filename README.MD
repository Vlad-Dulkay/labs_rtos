## Тема

FreeRTOS Thread Local Storage Pointers (TLS).

## Мета

Навчитися використовувати TLS-слоти (vTaskSetThreadLocalStoragePointer, xTaskGetThreadLocalStoragePointer) для зберігання персонального стану задачі. Реалізувати thread-safe модулі без глобальних змінних на базі TLS.

## Опис

1\. Створити **Ntasks** задач за своїм варіантом:
```c
for (int i = 0; i < Ntasks; ++i)
		xTaskCreate(vWorker, "Task", 1024, (void*)(uintptr_t)i, 1, NULL);
```
2\. Ініціалізувати TLS у задачі (наприклад):
- a) У тілі vWorker(void *arg):
	1. Визначити номер задачі i = (int)(uintptr_t)arg;
	2. Створити TaskContext і Profile згідно свого варіанта;
	3. Покласти їх у TLS відповідно до ідексів варіанту V1/V2

3\. Задати цикл роботи задачі в залежності від варіанту:

- a) Кожна задача виконує Ni ітерацій:

	1. Ni = 10 * Ntask + IDX;
	2. Збільшити ctx->iter++;
	3. Оновити ctx->checksum – CRC8_SAE_J1850, рахується по двох змінних iter та seed.

- b) BurstMode – кількісь накопичень у буфері TLS (3 рядка згідно з варіантом), які потрібно друкуват пакетно після накопичення відповідної кількості).

- c) Вивід інформації в такому форматі:

	1. [Task <name>] Tick:<tick> Iter:<iter> Sum:0x%08X

- d) Виконати затримку згідно режиму:
	1. busy: короткий цикл busy_loop(baseCycles + 800*i);
	
4\. Завершення задачі:
- a) Якщо залишилися логи у буфері — вивести їх (burst_flush()).
- b) Надрукувати "Task finished <Task #>".
- c) Звільнити пам’ять TLS (vPortFree(ctx); vPortFree(prof);).
- d) Завершити задачу (vTaskDelete(NULL)).

## Відомі дані (Варіант 3)

* **Варіант студента:** 3
* **Загальна кількість Task:** 3
* **Тип затримки:** `Busy`
* **Кількість накопичень у буфері для Burst:** 3 (Logs друкуються партіями по 3 рядки)

### Конфіги Tasks

| Параметри | Значення | Опис |
| :--- | :--- | :--- |
| **TLS 1** | `task_context_t` | Зберігає динамічний стан (counters, checksums, buffers). |
| **TLS 0** | `profile_t` | Зберігає статистичну конфігурацію (mode, Busy). |
| **Busy cycles** | 19600 cycles | Початок затримки для Task. |
| **Крок** | 800 cycles | Збільшення затримки для кожного наступного завдання. |
| **Ітерації** | 33 | Розрахувати як Ni = 10  \ N + IDX. |

## Результат
~~~
[Task T03_0] Tick:20 Iter:1 Sum:0x0000000C
[Task T03_0] Tick:21 Iter:2 Sum:0x000000ED
[Task T03_0] Tick:24 Iter:3 Sum:0x000000B2
[Task T03_1] Tick:21 Iter:1 Sum:0x0000000C
[Task T03_1] Tick:23 Iter:2 Sum:0x000000ED
[Task T03_1] Tick:25 Iter:3 Sum:0x000000B2
[Task T03_0] Tick:29 Iter:4 Sum:0x00000032
[Task T03_0] Tick:30 Iter:5 Sum:0x0000006D
[Task T03_0] Tick:32 Iter:6 Sum:0x0000008C
[Task T03_1] Tick:40 Iter:4 Sum:0x00000032
[Task T03_1] Tick:42 Iter:5 Sum:0x0000006D
[Task T03_1] Tick:43 Iter:6 Sum:0x0000008C
[Task T03_0] Tick:52 Iter:7 Sum:0x000000D3
[Task T03_0] Tick:53 Iter:8 Sum:0x00000091
[Task T03_0] Tick:55 Iter:9 Sum:0x000000CE
[Task T03_1] Tick:63 Iter:7 Sum:0x000000D3
[Task T03_1] Tick:65 Iter:8 Sum:0x00000091
[Task T03_1] Tick:66 Iter:9 Sum:0x000000CE
[Task T03_0] Tick:74 Iter:10 Sum:0x0000002F
[Task T03_0] Tick:76 Iter:11 Sum:0x00000070
[Task T03_0] Tick:77 Iter:12 Sum:0x000000F0
[Task T03_1] Tick:86 Iter:10 Sum:0x0000002F
[Task T03_1] Tick:88 Iter:11 Sum:0x00000070
[Task T03_1] Tick:89 Iter:12 Sum:0x000000F0
[Task T03_2] Tick:22 Iter:1 Sum:0x0000000C
[Task T03_2] Tick:25 Iter:2 Sum:0x000000ED
[Task T03_2] Tick:26 Iter:3 Sum:0x000000B2
[Task T03_1] Tick:109 Iter:13 Sum:0x000000AF
[Task T03_1] Tick:111 Iter:14 Sum:0x0000004E
[Task T03_1] Tick:113 Iter:15 Sum:0x00000011
[Task T03_2] Tick:121 Iter:4 Sum:0x00000032
[Task T03_2] Tick:123 Iter:5 Sum:0x0000006D
[Task T03_2] Tick:124 Iter:6 Sum:0x0000008C
[Task T03_1] Tick:133 Iter:16 Sum:0x000000CA
[Task T03_1] Tick:134 Iter:17 Sum:0x00000095
[Task T03_1] Tick:136 Iter:18 Sum:0x00000074
[Task T03_2] Tick:145 Iter:7 Sum:0x000000D3
[Task T03_2] Tick:146 Iter:8 Sum:0x00000091
[Task T03_2] Tick:148 Iter:9 Sum:0x000000CE
[Task T03_1] Tick:157 Iter:19 Sum:0x0000002B
[Task T03_1] Tick:158 Iter:20 Sum:0x000000AB
[Task T03_1] Tick:160 Iter:21 Sum:0x000000F4
[Task T03_2] Tick:168 Iter:10 Sum:0x0000002F
[Task T03_2] Tick:170 Iter:11 Sum:0x00000070
[Task T03_2] Tick:172 Iter:12 Sum:0x000000F0
[Task T03_0] Tick:98 Iter:13 Sum:0x000000AF
[Task T03_0] Tick:99 Iter:14 Sum:0x0000004E
[Task T03_0] Tick:101 Iter:15 Sum:0x00000011
[Task T03_2] Tick:192 Iter:13 Sum:0x000000AF
[Task T03_2] Tick:194 Iter:14 Sum:0x0000004E
[Task T03_2] Tick:196 Iter:15 Sum:0x00000011
[Task T03_0] Tick:204 Iter:16 Sum:0x000000CA
[Task T03_0] Tick:205 Iter:17 Sum:0x00000095
[Task T03_0] Tick:207 Iter:18 Sum:0x00000074
[Task T03_2] Tick:216 Iter:16 Sum:0x000000CA
[Task T03_2] Tick:218 Iter:17 Sum:0x00000095
[Task T03_2] Tick:219 Iter:18 Sum:0x00000074
[Task T03_0] Tick:228 Iter:19 Sum:0x0000002B
[Task T03_0] Tick:229 Iter:20 Sum:0x000000AB
[Task T03_0] Tick:231 Iter:21 Sum:0x000000F4
[Task T03_2] Tick:240 Iter:19 Sum:0x0000002B
[Task T03_2] Tick:242 Iter:20 Sum:0x000000AB
[Task T03_2] Tick:243 Iter:21 Sum:0x000000F4
[Task T03_0] Tick:252 Iter:22 Sum:0x00000015
[Task T03_0] Tick:253 Iter:23 Sum:0x0000004A
[Task T03_0] Tick:255 Iter:24 Sum:0x00000008
[Task T03_2] Tick:264 Iter:22 Sum:0x00000015
[Task T03_2] Tick:266 Iter:23 Sum:0x0000004A
[Task T03_2] Tick:267 Iter:24 Sum:0x00000008
[Task T03_0] Tick:276 Iter:25 Sum:0x00000057
[Task T03_0] Tick:277 Iter:26 Sum:0x000000B6
[Task T03_0] Tick:279 Iter:27 Sum:0x000000E9
[Task T03_2] Tick:288 Iter:25 Sum:0x00000057
[Task T03_2] Tick:290 Iter:26 Sum:0x000000B6
[Task T03_2] Tick:291 Iter:27 Sum:0x000000E9
[Task T03_0] Tick:300 Iter:28 Sum:0x00000069
[Task T03_0] Tick:301 Iter:29 Sum:0x00000036
[Task T03_0] Tick:303 Iter:30 Sum:0x000000D7
[Task T03_2] Tick:312 Iter:28 Sum:0x00000069
[Task T03_2] Tick:313 Iter:29 Sum:0x00000036
[Task T03_2] Tick:315 Iter:30 Sum:0x000000D7
[Task T03_0] Tick:324 Iter:31 Sum:0x00000088
[Task T03_0] Tick:325 Iter:32 Sum:0x0000007C
[Task T03_0] Tick:327 Iter:33 Sum:0x00000023
[Task T03_2] Tick:336 Iter:31 Sum:0x00000088
[Task T03_2] Tick:337 Iter:32 Sum:0x0000007C
[Task T03_2] Tick:339 Iter:33 Sum:0x00000023
[Task T03_1] Tick:180 Iter:22 Sum:0x00000015
[Task T03_1] Tick:182 Iter:23 Sum:0x0000004A
[Task T03_1] Tick:183 Iter:24 Sum:0x00000008
Task finished T03_0
Task finished T03_2
[Task T03_1] Tick:372 Iter:25 Sum:0x00000057
[Task T03_1] Tick:373 Iter:26 Sum:0x000000B6
[Task T03_1] Tick:375 Iter:27 Sum:0x000000E9
[Task T03_1] Tick:387 Iter:28 Sum:0x00000069
[Task T03_1] Tick:388 Iter:29 Sum:0x00000036
[Task T03_1] Tick:390 Iter:30 Sum:0x000000D7
[Task T03_1] Tick:399 Iter:31 Sum:0x00000088
[Task T03_1] Tick:400 Iter:32 Sum:0x0000007C
[Task T03_1] Tick:402 Iter:33 Sum:0x00000023
Task finished T03_1
~~~

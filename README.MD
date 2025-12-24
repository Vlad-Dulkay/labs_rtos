## Тема

Direct to task notification, software timers у FreeRTOS.

## Мета

Ознайомитись з механізмом direct-to-task notification у FreeRTOS як легкою альтернативою семафорам та чергам. Навчитися використовувати програмні таймери (software timers) для періодичних та відкладених подій.

## Опис

Результатом має бути демо-проєкт, у якому:
- Є не менше 3 задач.

Використовуються:
- direct-to-task notifications для сигналізації між задачами та/або з ISR,
- принаймні 2 програмні таймери: один періодичний, один одноразовий (one-shot),
- хоча б один notification використовується як лічильний семафор або носій даних (value).

Сюжет демо-проєкту: 
“Логер подій з буферами” – події генеруються псевдовипадково, логер час від часу їх “зливає” в консоль.

Задачі: ProducerTask (генерує події), LoggerTask (формує текст логів), StatsTask (рахує статистику подій).

Використання direct-to-task notifications: ProducerTask кілька разів викликає xTaskNotifyGive() для LoggerTask → LoggerTask через ulTaskNotifyTake(pdTRUE, ...) дізнається, скільки подій накопичилось; LoggerTask notification-ом будить StatsTask, коли “пакет” залоговано.

Таймери (periodic / one-shot): Periodic - раз на 1с таймер просить StatsTask вивести статистику (через notification).

One-shot - таймер “timeout активності” –  якщо протягом, наприклад, 5 с не було подій, callback надсилає notification у LoggerTask про “Idle state”.

Спецумова: лічильник / value: LoggerTask використовує notification як лічильний семафор (скільки подій надійшло між обробками)


## Результат
~~~
Demo started: Producer, Logger, Stats. Timers: periodic 1000ms, idle 5000ms
I (279) main_task: Returned from app_main()
[    20 ms] Producer: produced event 1 (burst)
[    26 ms] Producer: produced event 2 (burst)
[    31 ms] Producer: produced event 3 (burst)
[   220 ms] Logger: processing batch: 3 events
    [   220 ms] LOG: id=1 produced_at=20 ms text=Event #1
    [   220 ms] LOG: id=2 produced_at=26 ms text=Event #2
    [   223 ms] LOG: id=3 produced_at=31 ms text=Event #3
[   228 ms] Stats: received report from Logger: 3 events
[   660 ms] Logger: processing batch: 1 events
    [   660 ms] LOG: id=4 produced_at=660 ms text=Event #4
[   660 ms] Stats: received report from Logger: 1 events
[   660 ms] Producer: produced event 4 (burst)
[   667 ms] Producer: produced event 5 (burst)
[   860 ms] Logger: processing batch: 1 events
    [   860 ms] LOG: id=5 produced_at=667 ms text=Event #5
[   860 ms] Stats: received report from Logger: 1 events
[  1020 ms] Stats: PERIODIC REPORT: total_events=5 total_batches=3
[  2020 ms] Stats: PERIODIC REPORT: total_events=5 total_batches=3
[  3020 ms] Stats: PERIODIC REPORT: total_events=5 total_batches=3
[  4020 ms] Stats: PERIODIC REPORT: total_events=5 total_batches=3
[  5020 ms] Stats: PERIODIC REPORT: total_events=5 total_batches=3
[  5667 ms] Logger: IDLE state (no events for 5000 ms)
[  5737 ms] Producer: produced event 6 (burst)
[  5737 ms] Producer: produced event 7 (burst)
[  5867 ms] Logger: processing batch: 2 events
    [  5867 ms] LOG: id=6 produced_at=5737 ms text=Event #6
    [  5867 ms] LOG: id=7 produced_at=5737 ms text=Event #7
[  5870 ms] Stats: received report from Logger: 2 events
[  6020 ms] Stats: PERIODIC REPORT: total_events=7 total_batches=4
~~~

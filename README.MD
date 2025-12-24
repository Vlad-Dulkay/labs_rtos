## Тема

Вступ у FreeRTOS. Ознайомлення з базовими функціями.

## Мета

Ознайомитися з процесом налаштування FreeRTOS для ESP-32, навчитися створювати, компілювати, запускати та налагоджувати проєкти FreeRTOS;
опанувати базові операції з задачами й пріоритетами.

## Опис

1. Створити 3 періодичні задачі τ1, τ2, τ3 з періодами T1, T2, T3 (негармонічні). Дати кожній задачі ім`я з префіксом: перші дві літери прізвища та наступні дві — імені. 
2. Кожна задача: у циклі робить “роботу” тривалістю Ci (імітувати busy-loop/штучною затримкою) і логує часові мітки старт/фініш (tick).

## Відомі дані (Варіант 3)

На основі варіанту було розраховані наступні параметри:
* **Префікс:** `DUVL_`
* **Періоди:**
    * T1 = 16 ms
    * T2 = 24 ms
    * T3 = 37 ms
* **Час обчислення:**
    * C1 = 2 ms
    * C2 = 4 ms
    * C3 = 4 ms
* **Пріорітети:**
    * Rule: t2>t1>t3 (так як варіант не парний)
    * `DUVL_Task1`: Priority 2
    * `DUVL_Task2`: Priority 3 (Highest)
    * `DUVL_Task3`: Priority 1 (Lowest)

## Результат
~~~
T1 START tick 20
T2 START tick 20
I (276) main_task: Returned from app_main()
T3 START tick 20
T1 END tick 22
T2 END tick 24
T3 END tick 24
T1 START tick 36
T1 END tick 38
T2 START tick 44
T2 END tick 48
T1 START tick 52
T1 END tick 54
T3 START tick 57
T3 END tick 61
T2 START tick 68
T1 START tick 68
T1 END tick 70
T2 END tick 72
T1 START tick 84
T1 END tick 86
T2 START tick 92
T3 START tick 94
T2 END tick 96
T3 END tick 98
~~~

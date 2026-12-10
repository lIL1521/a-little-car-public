#include "system.h"
void fpu_test()
{
    unsigned long start = micros();

    // 核心技巧：使用 volatile 修饰累加变量，告诉编译器“不准优化我”
    volatile float sum = 0.0001f;

    // 让每次计算都依赖上一次的结果，形成长串依赖
    for (unsigned long i = 1; i <= 1000000; i++)
    {
        // 注意：这里除了乘法，还加了除法。除法在FPU中比乘法慢很多，最能体现差异
        sum = sum * 1.0001f + (float)i * 0.00001f;
    }

    unsigned long duration = micros() - start;

    // 打印结果，防止编译器把sum也优化掉（虽然加了volatile，打印一下更保险）
    Serial.print("计算结果(校验): ");
    Serial.println(sum);
    Serial.print("1,000,000次累加浮点运算耗时: ");
    Serial.print(duration);
    Serial.println(" 微秒");

    start = micros();
    volatile double sum_d = 0.0001;
    for (unsigned long i = 1; i <= 1000000; i++)
    {
        sum_d = sum_d * 1.0001 + (double)i * 0.00001;
    }
    unsigned long duration_d = micros() - start;
    Serial.printf("double 结果: %f\n", sum_d); // 同样会溢出为 inf
    Serial.printf("double 耗时: %lu 微秒\n", duration_d);

    Serial.println("====================================\n");
}
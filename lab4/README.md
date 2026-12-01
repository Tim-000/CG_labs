# Лабораторная работа №4

Вариант 2 - правильный октаэдр.

## Сборка и запуск

Для Windows нужны Visual Studio 2022 с C++, CMake, Git и Vulkan SDK. Компилятор `glslc` должен быть в `PATH`. Для запуска нужен драйвер с поддержкой Vulkan 1.3.

Выполните команды в PowerShell из папки `lab4`.

```powershell
cmake --preset msvc-debug
cmake --build build-debug --config Debug --parallel 2
.\build-debug\Debug\lab4-shadow-mapping.exe
```

# Лабораторная работа №1

Вариант 2 - правильный октаэдр.

## Сборка и запуск

Для Windows нужны Visual Studio 2022 с C++, CMake, Git и Vulkan SDK. Компилятор `glslc` должен быть в `PATH`.

Выполните команды в PowerShell из папки `lab1`.

```powershell
cmake --preset msvc-debug
cmake --build build-debug --config Debug --parallel 2
.\build-debug\Debug\vulkan-starter-app.exe
```

/**
 * @file main.cpp
 * Pokretač testova. Bez argumenata pokreće sve testove; sa argumentom samo one čije ime
 * počinje tim prefiksom, npr. `Tests.exe Red_`. Izlazni kod je 0 ako su svi testovi prošli.
 */

#include "test_okvir.h"

int main(int argc, char** argv)
{
    const char* prefiks = argc > 1 ? argv[1] : nullptr;
    return TestOkvir_PokreniSve(prefiks) == 0 ? 0 : 1;
}

// Teste smoke da IB00: o toolchain compila C++20 e a versao do produto chega ao codigo.
#include <cstdio>
#include <cstring>
#include <version>

int main() {
#if __cplusplus < 202002L
    std::puts("FALHA: compilador sem C++20");
    return 1;
#else
    const char* versao = IB_VERSION_STRING;
    if (std::strlen(versao) == 0) {
        std::puts("FALHA: versao vazia");
        return 1;
    }
    std::printf("ok: Illbleed Recompiled %s\n", versao);
    return 0;
#endif
}

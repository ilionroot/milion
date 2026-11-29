# Contribuindo com o Milion

Obrigado pelo interesse! O guia completo está em **[docs/DESENVOLVIMENTO.md](docs/DESENVOLVIMENTO.md)**.

Resumo:
1. Faça um fork e crie um branch (`git checkout -b minha-melhoria`).
2. Compile (`cmake -B build -G Ninja && cmake --build build`) e teste com o `MilionRender` e numa DAW.
3. Respeite as [regras de tempo real](docs/DESENVOLVIMENTO.md#regras-do-código-em-tempo-real) e use `"texto"_u` em strings com acento.
4. Em listas de escolha de parâmetros, só acrescente itens no fim.
5. Toda função nova precisa de teste em `Tests/MilionTests.cpp` (`ctest --test-dir build`).
6. O código precisa compilar no macOS, no Windows (MSVC) e no Linux (GCC): use só JUCE e a biblioteca padrão.
7. Abra um pull request explicando o que mudou e como você testou. O check **Testes** precisa passar; os builds dos três sistemas rodam depois do merge, na `main`.

Textos da interface e da documentação são em português do Brasil.

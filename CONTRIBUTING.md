# Contribuindo com o Milion

Obrigado pelo interesse! O guia completo está em **[docs/DESENVOLVIMENTO.md](docs/DESENVOLVIMENTO.md)**.

Resumo:
1. Faça um fork e crie um branch (`git checkout -b minha-melhoria`).
2. Compile (`cmake -B build -G Ninja && cmake --build build`) e teste com o `MilionRender` e numa DAW.
3. Respeite as [regras de tempo real](docs/DESENVOLVIMENTO.md#regras-do-código-em-tempo-real) e use `"texto"_u` em strings com acento.
4. Em listas de escolha de parâmetros, só acrescente itens no fim.
5. Abra um pull request explicando o que mudou e como você testou. O CI precisa passar.

Textos da interface e da documentação são em português do Brasil.

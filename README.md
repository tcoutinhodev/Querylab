# Querylab

Uma suite visual para perceber como uma base de dados funciona por dentro.
Motor escrito em **C**, interface web interativa.

## Módulos

| Módulo | O que mostra | Estado |
|---|---|---|
| B-Tree viewer | Inserções, splits e pesquisas animadas | motor em C pronto, UI por fazer |
| Query planner | SQL vira árvore de operadores (scan, filter, join) com custos | por fazer |
| ER editor | Diagramas que geram SQL (PostgreSQL, MySQL, SQLite) | por fazer |

## Apresentação do projeto

[docs/Querylab.pdf](docs/Querylab.pdf) explica o que é, para que serve, cada fase e os resultados, com gráficos feitos a partir dos números reais do motor. Regenera-se com `make pdf` (precisa de Python 3 e Chrome).

## Ver a B-Tree no browser

```bash
make run   # compila o motor em C e abre http://localhost:5173
```

## Correr os testes

```bash
make test
```

## Estrutura

```
engine/include   headers públicos (btree.h)
engine/src       implementação em C
engine/tests     testes
web/             interface (TypeScript, a vir)
docs/            decisões e notas
```

Ver [ROADMAP.md](ROADMAP.md).

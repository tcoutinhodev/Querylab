# Roadmap

## Fase 1: B-Tree
- [x] B-Tree em C (insert, search, dump JSON) com testes
- [x] Remoção (delete com merge e redistribuição), testada com invariantes
- [x] REPL em C + servidor de desenvolvimento + visualizador web (provisório até haver WASM)
- [ ] Compilar para WebAssembly
- [ ] Visualização animada no browser (descer a árvore, split, subir chave)

## Fase 2: SQL e query planner
- [x] Tokenizer e parser: CREATE, INSERT, SELECT, WHERE, JOIN, ORDER BY, LIMIT (erros com linha e coluna)
- [ ] Visualizador da AST no browser
- [ ] Estatísticas de tabelas (nº de linhas, seletividade)
- [ ] Operadores: Seq Scan, Index Scan, Filter, Hash Join, Nested Loop, Sort
- [ ] Modelo de custos e escolha do plano mais barato
- [ ] Visualização da árvore de execução com custos

## Fase 3: ER editor
- [ ] Editor de tabelas e relações (arrastar, FKs, crow's foot)
- [ ] Geração de SQL por dialeto
- [ ] Validação (PK em falta, tipos de FK, ciclos)
- [ ] Importar SQL e gerar o diagrama
- [ ] Diff de schemas e geração de migrações (ALTER TABLE)
- [ ] Auto-layout

## Fase 4: polimento
- [ ] Tema escuro, animações, design consistente
- [ ] README com GIFs e demo online

## Fase 5: portfólio no GitHub
- [ ] Criar o repositório no GitHub e fazer o primeiro push
- [ ] Licença (MIT) e .github com CI (make test a cada push)
- [ ] GIFs do visualizador no README
- [ ] Demo online (GitHub Pages, depois do WASM)

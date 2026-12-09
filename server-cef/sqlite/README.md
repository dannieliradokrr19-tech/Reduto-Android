# Volts RP — banco SQLite (open.mp)

## API verificada

O include oficial `omp_database.inc` declara as natives SQLite do open.mp. A API moderna é:

- `DB_Open("volts.db")` — abre/cria o arquivo dentro de `scriptfiles/`.
- `DB_Close(db)` — fecha a conexão.
- `DB_ExecuteQuery(db, query, ...)` — executa SQL (aceita formatação Pawn variádica); retorna um handle `DBResult` (os handles válidos começam em 1). Sempre liberar resultados com `DB_FreeResultSet`.
- `DB_FreeResultSet(result)` — libera o resultado.
- `DB_GetRowCount(result)`, `DB_SelectNextRow(result)`.
- `DB_GetFieldStringByName`, `DB_GetFieldIntByName` e equivalentes por índice.

As funções antigas em minúsculas (`db_open`, `db_query` etc.) existem como aliases de compatibilidade e estão marcadas como deprecated no include atual. Preferir as funções modernas.

Referências oficiais:
- https://github.com/openmultiplayer/omp-stdlib/blob/master/omp_database.inc
- https://open.mp/docs/scripting/functions/DB_ExecuteQuery
- https://open.mp/docs/scripting/functions/db_open

**Sobre `Databases.so`:** não encontrei documentação oficial que identifique um componente open.mp com esse nome e que garanta ser a implementação dessas natives. O contrato verificável é o `omp_database.inc` do projeto `omp-stdlib` e as natives SQLite documentadas pelo open.mp. Portanto, não se deve presumir que um arquivo chamado `Databases.so` exporta essa API; confirme com a hospedagem qual componente está carregado e valide um pequeno script de abertura/consulta no servidor. O open.mp documenta `DB_Open` para abrir/criar o arquivo em `scriptfiles/`.

## Arquivo de banco

Copie `schema.sql` para a hospedagem e execute-o no banco `volts.db` localizado em `scriptfiles/`. O arquivo SQL não contém credenciais e não deve ser empacotado no APK.

A gamemode deve abrir o banco no `OnGameModeInit`, habilitar `PRAGMA foreign_keys = ON` nessa conexão e fechar em `OnGameModeExit`.

## Regras implementadas no esquema

- `contas.usuario` é único sem diferenciar maiúsculas/minúsculas.
- `personagens.nome` é único sem diferenciar maiúsculas/minúsculas.
- Personagens pertencem a uma conta e são removidos com ela (`ON DELETE CASCADE`).
- Logs não possuem FK para `contas`; portanto, permanecem após a exclusão e guardam o ID histórico da conta.
- Datas usam `CURRENT_TIMESTAMP` em UTC no formato SQLite.

## Segurança e limites da integração atual

Este repositório contém o cliente Android e a preparação CEF em `server-cef/`; não contém a gamemode Pawn do Volts nesta branch. Por isso, este commit prepara e documenta o esquema, mas **não declara cadastro/login/seleção de personagens integrados**.

Não armazenar senha pura. A gamemode precisa usar uma implementação de hash de senha apropriada (preferencialmente Argon2id ou bcrypt, com salt e custo configurável) no servidor. O hash não deve ser calculado nem validado no APK. Não usar SHA-256 simples como substituto de password hashing. Antes de codificar a camada de autenticação, confirmar qual componente de hash está instalado e qual API fornece.

O `DB_ExecuteQuery` não deve receber strings do jogador concatenadas diretamente no SQL. Escapar corretamente entradas ou usar uma camada de consulta segura; validar limites e caracteres de usuário/personagem/email no servidor. Consultas devem validar handles e liberar cada `DBResult` com `DB_FreeResultSet`; não interprete `DB_ExecuteQuery` como booleano de sucesso. Use a formatação documentada do Pawn/SQLite sem concatenar texto do jogador no SQL, e teste caracteres especiais e limites. Registre falhas sem expor senha/hash nos logs.

## Próxima etapa de integração

1. Incorporar este módulo/schema ao repositório da gamemode Pawn (não presente aqui).
2. Confirmar o componente SQLite e o componente de hash efetivamente carregados na hospedagem.
3. Implementar cadastro, login, seleção/criação de personagem e logs na gamemode.
4. Ligar eventos CEF à gamemode usando o protocolo já documentado em `../README.md` e validar o cliente Android nas ABIs `armeabi-v7a` e `arm64-v8a`.

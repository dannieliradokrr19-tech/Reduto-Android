# CEF Android — auditoria de compatibilidade

## Estado confirmado
- O include oficial `server-cef/SAMPMobileCef.inc` usa o protocolo SA-MP Mobile CEF v1: `u16 packetId`, `u32 rpcId` e, em seguida, os campos de cada RPC. Não há `browserId` no protocolo v1.
- O código nativo do projeto alternativo AgusSamp usa protocolo v2: `u16 packetId`, `u32 rpcId`, `u16 browserId` e os campos da RPC.
- Portanto, o cliente v2 não conversa diretamente com o include v1. É necessário portar o cliente para v1 ou escrever um include de servidor v2. Não misturar os dois formatos.
- O repositório oficial informa que o código-fonte cliente C++/Java não é distribuído; o pacote pré-compilado fornecido no projeto Volts foi diagnosticado como ARM32. Ele não atende ao ABI ARM64.
- A alternativa AgusSamp usa Android WebView e publica código-fonte C++/Java; isso é uma implementação de WebView, não um pacote Chromium CEF independente.

## Integração Volts ainda não aplicada
- `CNetGame` recebe pacotes por `UpdateNetwork()` e atualmente trata o pacote customizado 251. O ID 252 aparenta estar livre nesse switch, mas precisa ser reservado e confirmado em todo o protocolo do servidor antes de uso.
- A atividade Android real é `com.nexion.online.SAMP` (arquivo `app/src/main/java/com/lurion/rp/SAMP.java`).
- O projeto Volts já mantém `armeabi-v7a` e `arm64-v8a`; essa configuração deve permanecer intacta.
- A integração Java precisa respeitar a `SurfaceView` do jogo, ciclo de vida da Activity, pause/resume e teclado/touch. Não inserir WebView no launcher por engano.

## Próximo passo técnico
Portar a implementação WebView para o cliente Volts como navegador único (browser ID fixo 0), adaptando o protocolo v2 para o protocolo v1 do include já adicionado. Depois compilar/testar as duas ABIs em Release. Antes de habilitar no servidor de produção, validar em uma cópia/teste do gamemode.

## Dependências do servidor
O include oficial declara dependências Pawn.RakNet, pawn-json e SA-MP GVar. Para open.mp, usar a compilação compatível com open.mp do Pawn.RakNet e instalá-la como componente, conforme a documentação oficial do open.mp. O include sozinho não instala binários nem ativa CEF.

## Fontes
- https://github.com/denis-akazuki/samp-mobile-cef
- https://github.com/taxguzqwerty/SAMP-MOBILE-CEF-LAUNCHER-AGUSSAMP
- https://open.mp/pt-BR/docs/server/Installation
- https://open.mp/pt-BR/docs/server/components

Este documento registra a auditoria; não declara a integração concluída.
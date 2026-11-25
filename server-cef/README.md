# Volts RP — preparação do CEF Android

Este diretório contém o include Pawn do projeto SA-MP Mobile CEF, preservando o aviso de copyright original.

## Dependências exigidas pelo include
O include exige estes plugins/includes no servidor:
- Pawn.RakNet
- pawn-json
- SA-MP GVar Plugin

Eles ainda precisam ser instalados no ambiente open.mp com binários compatíveis com o sistema operacional da hospedagem. Copiar apenas o arquivo .inc não instala os plugins.

## Configuração do gamemode
1. Incluir, nesta ordem:
   ```pawn
   #include <Pawn.RakNet>
   #include <json>
   #include <gvar>
   #include <SAMPMobileCef>
   ```
2. Reservar um ID de pacote livre e igual no cliente e servidor. A implementação de referência usa 252:
   ```pawn
   #define CEF_PACKET_ID 252
   ```
3. Em OnGameModeInit, chamar CefSetPacketId(CEF_PACKET_ID).

## Atenção — estado desta preparação
O include foi adicionado como base, mas ainda não está conectado ao gamemode Volts nem implantado na hospedagem. O cliente Android também ainda precisa ser adaptado ao protocolo deste include e compilado/testado em ARM32 e ARM64.

O include de referência usa um navegador por jogador. Não misturar com o protocolo alternativo que adiciona browserId a cada RPC.

Referência: https://github.com/denis-akazuki/samp-mobile-cef
Copyright © 2024 Denis Akazuki. O comentário de copyright do include foi mantido.
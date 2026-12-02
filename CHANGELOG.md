# Histórico de versões

## 0.1.14 — copiar QR Code individual

- Na janela de exportação, o botão direito sobre o QR oferece **Copiar QR Code**. **Ctrl+C** também copia a imagem.
- A cópia contém somente o QR individual, com margem branca e escala inteira para preservar a leitura. A janela confirma a cópia ou informa se a área de transferência está ocupada.
- Nome do produto padronizado como **MSK Authenticator**, preservando o cofre e a atualização das instalações anteriores.

## 0.1.13 — fixação opcional

- O padrão inicial passa a ser uma janela comum, sem reservar a lateral do monitor.
- A fixação ocorre somente por escolha em **Fixar à direita** ou **F9**; a preferência escolhida continua sendo lembrada.
- Na versão 0.1.12, **Soltar da lateral** ou **F9** já permite desfazer o encaixe e salvar essa escolha.

## 0.1.12 — lateral direita reservada e largura reduzida

- Largura inicial reduzida de 480 para 240 pontos lógicos, com cartões e controles reorganizados verticalmente.
- O modo **Fixar à direita** reserva uma faixa do monitor por meio da AppBar do Windows, respeitada pelas outras janelas maximizadas.
- **Soltar da lateral** ou **F9** alterna o modo; a escolha é lembrada nas próximas aberturas.
- Soltar ou fechar o módulo devolve o espaço reservado à área de trabalho.
- Testes cobrem reserva e devolução da área, uma janela maximizada e o layout compacto em diferentes escalas de DPI.

## 0.1.11 — colar QR, legibilidade e janela de renomeação

- Corrige a leitura de QR com fundo transparente e mantém suporte a bitmaps com alpha não utilizado.
- Importa PNG, DIB, DIBV5 e bitmap da área de transferência em memória, com tentativas entre os formatos disponíveis.
- Explica na própria janela quando a imagem está ilegível, contém vários QRs ou não representa uma conta TOTP.
- Aumenta as fontes dos detalhes, ações e avisos das contas.
- A janela **Renomear conta** passa a usar o tema escuro e respeitar a escala do monitor.
- Testes isolados cobrem imagens, entradas inválidas, confirmação e cancelamento dos diálogos.

## 0.1.10 — confirmação de atualização com o tema do módulo

- A confirmação usa o tema escuro, a tipografia e os botões do Autenticador.
- Exibe a versão disponível e permite escolher **Atualizar agora** ou **Agora não**.
- O cancelamento mantém o módulo aberto; a instalação depende da confirmação explícita.

## 0.1.9 — aviso de atualização no menu Sobre

- Consulta atualizações em toda abertura do módulo, após a entrada com senha.
- O menu **Sobre** alterna entre vermelho e branco a cada segundo quando há uma versão nova.
- A edição portátil também avisa sobre versões novas e permite abrir a página de download.

## 0.1.8 — criação de senha e visual do módulo

- Corrige a derivação da senha com o modo HMAC exigido pelo PBKDF2 do Windows.
- Tela de senha refeita com a paleta escura e os botões do MSK Autenticador.
- Mensagens de validação exibidas na própria tela, sem janela de erro separada.

## 0.1.7 — ajuste da tela de senha

- Mais espaço para os campos e botões da tela de senha, com dimensões adaptadas à escala do Windows.
- Centralização da janela de senha na área de trabalho.

## 0.1.6 — senha de acesso e atualização pela aba Sobre

- O módulo solicita a criação de uma senha no primeiro uso e exige a senha para abrir nas próximas vezes.
- A aba **Sobre** permite verificar e instalar uma atualização validada.

## 0.1.5 — colar QR da área de transferência

- Importação de imagem copiada pelo menu **Adicionar QR** ou pelo atalho **Ctrl+V**.
- A imagem é lida em memória, sem criar uma cópia em disco.

## 0.1.4 — janela estreita, câmera, exportação e atualização

- Largura inicial reduzida de 960 para 480 pontos lógicos, com cartões reorganizados.
- Importação de QR pela câmera do computador.
- Exportação individual de conta TOTP como QR para Google Authenticator, somente na tela.
- Verificação automática de releases estáveis no GitHub, conferência de SHA-256 e instalação silenciosa na edição instalada.
- Inclusão da licença do libzint, usado para gerar QRs.

## 0.1.3 — pacote inicial para GitHub

- Aplicativo nativo para Windows x64 com cofre local protegido por DPAPI.
- Importação de QR TOTP e geração de códigos de 6 ou 8 dígitos.
- Interface compacta com renomeação, exclusão e ordenação das contas por arraste.
- Cópia do código por duplo clique, aviso temporário e limpeza condicional da área de transferência após 30 segundos.
- Ícone próprio incorporado ao executável.
- Instalador por usuário criado com Inno Setup 7, com atalhos e desinstalação que preserva o cofre local.

O executável não possui assinatura digital e esta versão ainda não passou por revisão de segurança independente nem ensaio em computadores limpos.

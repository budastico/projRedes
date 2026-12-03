NetBoX — Redes de Computadores 2026/2027
Grupo 80, Turno RCL08

-Compilar e arrancar

Na pasta que contém o Makefile, executar:

    make
    ./user -m 60000

A opção -m indica a porta TCP local em que o programa recebe pedidos de
outros peers. A porta 60000 é apenas um exemplo. Pode ser usada qualquer
porta livre entre 1 e 65535 que o sistema permita abrir. Ao correr duas
instâncias na mesma máquina, deve ser usada uma porta diferente em cada uma.

O Directory Server (DS) está configurado por defeito com o endereço
193.136.138.142 e a porta 59000. As opções -n e -p permitem alterar,
respetivamente, o endereço e a porta do DS.


-Publicar e descarregar um ficheiro

1. Arrancar a instância publicadora na pasta do projeto, que contém
   o ficheiro testficheiro.txt fornecido com a entrega. Depois de o
   programa arrancar, introduzir os seguintes comandos:

       login UID PASSWORD
       publish testficheiro.txt teste

   Substituir UID e PASSWORD pelo número de utilizador de seis dígitos
   e pela palavra-passe do utilizador. Manter a instância aberta para
   que possa enviar o ficheiro.

2. Arrancar a instância recetora noutra pasta para guardar a cópia
   em separado. Se essa pasta for uma subpasta do projeto, pode usar-se
   ../user -m 60001. Com o programa aberto, consultar as versões do
   ficheiro e pedir o download com os seguintes comandos:

       versions testficheiro.txt
       get testficheiro.txt

   A consulta de versões e a descarga estão disponíveis sem iniciar sessão.
   A cópia fica na pasta a partir da qual foi iniciada a instância recetora.
   Para terminar, executar logout na instância publicadora e exit nas duas.


-Observações

O list mostra até 50 nomes. Se um ficheiro ficar de fora da lista,
é possível pesquisá-lo diretamente pelo nome com versions filename.
Se o DS devolver versões, o ficheiro está publicado. O comando
publish também indica se a publicação foi aceite pelo DS.


-Decisões de implementação

O where é uma operação interna do get. A sintaxe get filename segue a
lista de comandos do enunciado. Depois de selecionar a versão, o programa
usa o where para obter o IP e a porta do publicador junto do DS antes
de abrir a ligação TCP.

O get usa a lista obtida com versions filename na mesma instância.
Se ainda não tiver sido feita a consulta, o programa indica que é
preciso correr versions primeiro. Se o DS indicar que não há versões,
o programa informa o utilizador. Se houver apenas uma versão, seleciona-a
automaticamente. Se houver várias, pede o UID do publicador pretendido.


-Testes realizados

Com o DS oficial, usámos o nosso programa para localizar outro publicador
e descarregar dois ficheiros: um de texto (20 bytes) e uma imagem JPEG
(63 678 bytes). Num teste entre os nossos portáteis, o DS também devolveu
o endereço do publicador, mas a ligação TCP expirou antes da transferência.

Para testar também o nosso servidor e controlar as condições da rede,
usámos o programa localmente com um DS simulado. No teste de concorrência,
mantivemos uma transferência de 10 MB em curso e iniciámos outra para o
mesmo publicador. A segunda terminou antes de retomarmos a leitura da
primeira. No fim, comparámos ambas as cópias com o original, byte a byte.
Verificámos também que a interface do publicador respondeu a list enquanto
servia uma transferência.

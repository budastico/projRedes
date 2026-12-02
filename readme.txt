NetBoX

Compila com make e arranca com ./user -m 60000.
Podes mudar o endereço e a porta do Directory Server com -n e -p.

Para testar, usa o ficheiro testficheiro.txt fornecido na pasta do projeto e escreve no programa:

    login UID PASSWORD
    publish testficheiro.txt teste

Abre outra instância do user noutra pasta, com -m 60001, e escreve:

    versions testficheiro.txt
    get testficheiro.txt

Se houver várias versões, o get pede o UID que aparece na versão que
queres descarregar. O programa localiza esse peer junto do DS e guarda
a cópia na pasta da segunda instância. No fim, faz logout na primeira
e exit nas duas.

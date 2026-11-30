NetBoX

Compila com make e arranca com ./user -m 60000.
Podes mudar o endereço e a porta do Directory Server com -n e -p.

Para testar, coloca teste.txt na pasta atual e escreve no programa:

    login UID PASSWORD
    publish teste.txt teste

Abre outra instância do user noutra pasta, com -m 60001, e escreve:

    versions teste.txt
    where teste.txt UID
    get teste.txt

Usa no where o UID de quem publicou o ficheiro. A cópia fica na pasta
da segunda instância. No fim, faz logout na primeira e exit nas duas.

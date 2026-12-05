import fcntl
import os
import pty
import select
import signal
import struct
import subprocess
import sys
import termios
import time


def dimensoes(fd, linhas, colunas):
    fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack("HHHH", linhas, colunas, 0, 0))


class Terminal:
    def __init__(self, argumentos):
        try:
            self.master, self.slave = pty.openpty()
        except OSError as erro:
            print(f"Pseudoterminal indisponível: {erro}", file=sys.stderr)
            sys.exit(77)
        dimensoes(self.slave, 30, 100)
        self.original = termios.tcgetattr(self.slave)
        self.processo = subprocess.Popen(
            argumentos, stdin=self.slave, stdout=self.slave, stderr=self.slave,
            env={**os.environ, "TERM": "xterm", "NO_COLOR": "1"},
        )
        self.buffer = bytearray()

    def enviar(self, dados):
        os.write(self.master, dados)

    def esperar(self, *textos):
        alvos = [texto.encode() for texto in textos]
        prazo = time.monotonic() + 5
        while True:
            for i, alvo in enumerate(alvos):
                if alvo in self.buffer:
                    fim = self.buffer.index(alvo) + len(alvo)
                    del self.buffer[:fim]
                    return i
            restante = prazo - time.monotonic()
            if restante <= 0 or not select.select([self.master], [], [], restante)[0]:
                raise AssertionError(f"Ausente: {textos!r} em {self.buffer[-1800:]!r}")
            self.buffer.extend(os.read(self.master, 4096))

    def verificar_restauracao(self, status):
        self.esperar("\x1b[?1049l")
        assert self.processo.wait(timeout=5) == status
        assert termios.tcgetattr(self.slave) == self.original

    def fechar(self):
        if self.processo.poll() is None:
            self.processo.terminate()
            try:
                self.processo.wait(timeout=2)
            except subprocess.TimeoutExpired:
                self.processo.kill()
                self.processo.wait()
        os.close(self.master)
        os.close(self.slave)


def verificar_huge(binario, roteiro):
    terminal = Terminal([binario, "--huge", roteiro])
    try:
        terminal.esperar("Passo 0/10")
        terminal.esperar("HugeTLB 2 MiB")
        terminal.enviar(b"l")
        caso = terminal.esperar("Passo 1/10", "mmap falhou")
        if caso == 0:
            terminal.esperar("mapeado: 2097152 B")
        else:
            terminal.esperar("errno=")
            terminal.esperar("Sessão preservada")
            terminal.enviar(b"?")
            terminal.esperar("Passo 0/10")
            terminal.esperar("Arena ainda não inicializada")
        terminal.enviar(b"q")
        terminal.verificar_restauracao(0)
    finally:
        terminal.fechar()


def principal():
    binario, roteiro = sys.argv[1:3]
    if len(sys.argv) > 3:
        verificar_huge(binario, roteiro)
        return
    argumentos = [binario, "--normal", "--intervalo-ms", "300", roteiro]
    terminal = Terminal(argumentos)
    try:
        terminal.esperar("Passo 0/10")
        terminal.esperar("PAUSADO")
        terminal.enviar(b"\x1b[C")
        terminal.esperar("Passo 1/10")
        terminal.esperar("memória inicializada com 64 bytes")
        terminal.esperar("PAUSADO")
        terminal.enviar(b"p")
        terminal.esperar("Passo 2/10")
        terminal.esperar("REPRODUZINDO")
        terminal.enviar(b"p")
        terminal.esperar("PAUSADO")
        terminal.enviar(b"\x1b[D")
        terminal.esperar("Passo 1/10")
        terminal.esperar("PAUSADO")
        terminal.enviar(b"o")
        terminal.esperar("Caminho do roteiro (Enter confirma")
        terminal.enviar(b"arquivo-inexistente.cmd\n")
        terminal.esperar("não foi possível abrir um roteiro regular")
        terminal.enviar(b"r")
        terminal.esperar("Passo 0/10")
        terminal.esperar("PAUSADO")
        terminal.enviar(b"?")
        terminal.esperar("Ajuda (? fecha)")
        terminal.enviar(b"?")
        # Intervalo editado na própria tela, em segundos.
        terminal.enviar(b"i")
        terminal.esperar("Intervalo em segundos")
        terminal.enviar(b"0,2\n")
        terminal.esperar("intervalo: 0,2 s")
        # Clique no botão Avançar (linha 29, coluna 17 em 100x30).
        terminal.enviar(b"\x1b[<0;17;29M")
        terminal.esperar("Passo 1/10")
        dimensoes(terminal.slave, 10, 30)
        terminal.processo.send_signal(signal.SIGWINCH)
        terminal.esperar("Amplie o terminal")
        dimensoes(terminal.slave, 30, 100)
        terminal.processo.send_signal(signal.SIGWINCH)
        terminal.enviar(b"p")
        terminal.esperar("Passo 10/10")
        terminal.esperar("16 bytes deslocados")
        terminal.esperar("PAUSADO")
        terminal.enviar(b"q")
        terminal.verificar_restauracao(0)
    finally:
        terminal.fechar()

    # Esc sozinho encerra.
    terminal = Terminal(argumentos)
    try:
        terminal.esperar("PAUSADO")
        terminal.enviar(b"\x1b")
        terminal.verificar_restauracao(0)
    finally:
        terminal.fechar()

    terminal = Terminal(argumentos)
    try:
        terminal.esperar("Passo 0/10")
        terminal.esperar("PAUSADO")
        terminal.processo.send_signal(signal.SIGTERM)
        terminal.verificar_restauracao(128 + signal.SIGTERM)
    finally:
        terminal.fechar()


if __name__ == "__main__":
    principal()

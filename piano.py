#!/usr/bin/env python3
"""
piano.py - Script Python pentru sintetizatorul polifonic ATmega328P

Detecteaza key-down si key-up de pe tastatura laptopului si trimite
comenzi prin USART catre microcontroler.
Citeste si afiseaza raspunsurile de la ATmega (echo/debug).

Functioneaza pe Wayland si X11 (fara pynput, foloseste termios).

Protocol:
  Tasta 1 apasata  -> trimite 'A' (NOTE ON  DO/C4)
  Tasta 1 eliberata -> trimite 'a' (NOTE OFF DO/C4)
  ... (analog pentru tastele 2-7)
  Tasta ESC / q     -> iesire din program

Dependinte:
  pip install pyserial

Utilizare:
  python3 piano.py                      # port default /dev/ttyUSB0
  python3 piano.py -p /dev/ttyACM0      # port custom
  python3 piano.py -b 38400             # baud rate custom
"""

import argparse
import sys
import os
import tty
import termios
import select
import threading
import time

try:
    import serial
except ImportError:
    print("EROARE: Lipseste modulul 'pyserial'.")
    print("Instaleaza cu: pip install pyserial")
    sys.exit(1)


# Mapare taste -> (index_nota, nume_nota)
KEY_MAP = {
    '1': (0, 'DO  (C4)'),
    '2': (1, 'RE  (D4)'),
    '3': (2, 'MI  (E4)'),
    '4': (3, 'FA  (F4)'),
    '5': (4, 'SOL (G4)'),
    '6': (5, 'LA  (A4)'),
    '7': (6, 'SI  (B4)'),
}

# Timp dupa care se trimite NOTE OFF automat (secunde)
RELEASE_TIMEOUT = 0.15


# Culori ANSI pentru output frumos
class Color:
    GREEN  = '\033[92m'
    RED    = '\033[91m'
    CYAN   = '\033[96m'
    YELLOW = '\033[93m'
    MAGENTA = '\033[95m'
    BOLD   = '\033[1m'
    DIM    = '\033[2m'
    RESET  = '\033[0m'


class PianoController:
    """Controller care gestioneaza tastatura si comunicatia seriala."""

    def __init__(self, port, baudrate):
        self.port = port
        self.baudrate = baudrate
        self.ser = None
        self.pressed_keys = set()  # Note active
        self.serial_lock = threading.Lock()
        self.running = True
        # Timere per-nota pentru auto-release
        self.release_timers = {}
        self.timer_lock = threading.Lock()

    def connect(self):
        """Deschide conexiunea seriala."""
        try:
            self.ser = serial.Serial(
                port=self.port,
                baudrate=self.baudrate,
                bytesize=serial.EIGHTBITS,
                parity=serial.PARITY_NONE,
                stopbits=serial.STOPBITS_ONE,
                timeout=0.1
            )
            self._print(f"{Color.GREEN}✓ Conectat la {self.port} @ {self.baudrate} baud{Color.RESET}")
            return True
        except serial.SerialException as e:
            self._print(f"{Color.RED}✗ Eroare conectare: {e}{Color.RESET}")
            return False

    def disconnect(self):
        """Inchide conexiunea seriala si trimite all-notes-off."""
        self.running = False
        # Opreste toate timerele
        with self.timer_lock:
            for t in self.release_timers.values():
                t.cancel()
            self.release_timers.clear()
        if self.ser and self.ser.is_open:
            # Trimite note-off pentru toate notele active
            with self.serial_lock:
                for note_idx in list(self.pressed_keys):
                    cmd = chr(ord('a') + note_idx)
                    self.ser.write(cmd.encode('ascii'))
                self.pressed_keys.clear()
            self.ser.close()
            self._print(f"\n{Color.YELLOW}Deconectat.{Color.RESET}")

    def _print(self, msg):
        """Print sigur in raw mode (adauga \\r pentru carriage return)."""
        sys.stdout.write(msg + '\r\n')
        sys.stdout.flush()

    def serial_reader_thread(self):
        """Thread care citeste continuu ce trimite ATmega inapoi."""
        while self.running:
            try:
                with self.serial_lock:
                    if self.ser and self.ser.is_open and self.ser.in_waiting > 0:
                        data = self.ser.read(self.ser.in_waiting)
                        text = data.decode('ascii', errors='replace').strip()
                        if text:
                            for line in text.split('\n'):
                                line = line.strip()
                                if line:
                                    self._print(f"  {Color.MAGENTA}⬅ ATmega: {line}{Color.RESET}")
            except (serial.SerialException, OSError):
                break
            except Exception:
                pass
            time.sleep(0.05)

    def send_note_on(self, note_idx, note_name):
        """Trimite comanda NOTE ON prin serial."""
        cmd = chr(ord('A') + note_idx)
        with self.serial_lock:
            if self.ser and self.ser.is_open:
                self.ser.write(cmd.encode('ascii'))
        self._print(f"  {Color.GREEN}▶ NOTE ON  {Color.BOLD}{note_name}{Color.RESET}"
                    f"  {Color.CYAN}[TX: '{cmd}']{Color.RESET}")

    def send_note_off(self, note_idx, note_name):
        """Trimite comanda NOTE OFF prin serial."""
        cmd = chr(ord('a') + note_idx)
        with self.serial_lock:
            if self.ser and self.ser.is_open:
                self.ser.write(cmd.encode('ascii'))
        self._print(f"  {Color.RED}■ NOTE OFF {Color.BOLD}{note_name}{Color.RESET}"
                    f"  {Color.CYAN}[TX: '{cmd}']{Color.RESET}")

    def _schedule_release(self, note_idx, note_name):
        """Programeaza un NOTE OFF dupa RELEASE_TIMEOUT secunde."""
        with self.timer_lock:
            # Anuleaza timer-ul anterior daca exista
            if note_idx in self.release_timers:
                self.release_timers[note_idx].cancel()

            def do_release():
                if note_idx in self.pressed_keys:
                    self.pressed_keys.discard(note_idx)
                    self.send_note_off(note_idx, note_name)
                with self.timer_lock:
                    self.release_timers.pop(note_idx, None)

            timer = threading.Timer(RELEASE_TIMEOUT, do_release)
            timer.daemon = True
            self.release_timers[note_idx] = timer
            timer.start()

    def handle_key(self, ch):
        """Proceseaza un caracter citit din terminal."""
        if ch in KEY_MAP:
            note_idx, note_name = KEY_MAP[ch]
            if note_idx not in self.pressed_keys:
                # Prima apasare -> NOTE ON
                self.pressed_keys.add(note_idx)
                self.send_note_on(note_idx, note_name)
            # (Re)programeaza release-ul (resetare la fiecare key-repeat)
            self._schedule_release(note_idx, note_name)

    def run(self):
        """Porneste listener-ul de tastatura si reader-ul serial."""
        self._print("")
        self._print(f"{Color.BOLD}{'='*50}{Color.RESET}")
        self._print(f"{Color.BOLD}  🎹 SINTETIZATOR POLIFONIC ATmega328P{Color.RESET}")
        self._print(f"{Color.BOLD}{'='*50}{Color.RESET}")
        self._print("")
        self._print(f"  Taste:  {Color.CYAN}1{Color.RESET}=DO  "
                    f"{Color.CYAN}2{Color.RESET}=RE  "
                    f"{Color.CYAN}3{Color.RESET}=MI  "
                    f"{Color.CYAN}4{Color.RESET}=FA  "
                    f"{Color.CYAN}5{Color.RESET}=SOL  "
                    f"{Color.CYAN}6{Color.RESET}=LA  "
                    f"{Color.CYAN}7{Color.RESET}=SI")
        self._print(f"  {Color.YELLOW}ESC / q{Color.RESET} = iesire")
        self._print("")
        self._print(f"  Port: {self.port}  |  Baud: {self.baudrate}")
        self._print(f"  Protocol: A-G = Note ON | a-g = Note OFF")
        self._print(f"  Release timeout: {int(RELEASE_TIMEOUT*1000)}ms")
        self._print("")
        self._print(f"  {Color.GREEN}▶{Color.RESET} = trimis catre ATmega")
        self._print(f"  {Color.MAGENTA}⬅{Color.RESET} = primit de la ATmega")
        self._print("")
        self._print(f"{Color.BOLD}  Apasa tastele 1-7 pentru a canta!{Color.RESET}")
        self._print(f"{'─'*50}")

        # Porneste thread-ul care citeste raspunsurile de la ATmega
        reader = threading.Thread(target=self.serial_reader_thread, daemon=True)
        reader.start()

        # Salveaza starea terminalului si trece in raw mode
        fd = sys.stdin.fileno()
        old_settings = termios.tcgetattr(fd)
        try:
            tty.setraw(fd)
            while self.running:
                # Asteapta input cu timeout (ca sa putem verifica self.running)
                if select.select([sys.stdin], [], [], 0.05)[0]:
                    ch = sys.stdin.read(1)
                    # ESC (0x1b) sau 'q' = iesire
                    if ch == '\x1b' or ch == 'q':
                        break
                    self.handle_key(ch)
        finally:
            # Restaureaza terminalul la starea normala
            termios.tcsetattr(fd, termios.TCSADRAIN, old_settings)


def main():
    parser = argparse.ArgumentParser(
        description='Piano MIDI controller pentru sintetizator ATmega328P'
    )
    parser.add_argument(
        '-p', '--port',
        default='/dev/ttyUSB0',
        help='Port serial (default: /dev/ttyUSB0)'
    )
    parser.add_argument(
        '-b', '--baud',
        type=int,
        default=38400,
        help='Baud rate (default: 38400)'
    )
    args = parser.parse_args()

    controller = PianoController(args.port, args.baud)

    if not controller.connect():
        sys.exit(1)

    try:
        controller.run()
    except KeyboardInterrupt:
        pass
    finally:
        controller.disconnect()


if __name__ == '__main__':
    main()

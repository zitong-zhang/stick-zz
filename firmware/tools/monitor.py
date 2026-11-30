#!/usr/bin/python3
# 用法: monitor.py [秒数，默认 10]    读取 StickS3 的串口输出，边收边打印
# 只能读到开始监听之后设备发来的内容。想看开机那一行，先开着监听再让设备重启
# （烧录完要按一下侧边键，芯片才会跑起来）。想确认设备在运行，看监听里有没有按键事件，或者看屏幕。
import codecs, glob, os, select, sys, termios, time, tty

WAIT = 8                                      # 读的过程中设备断开时，等它回来的最长时间（秒）


def open_port(wait):
    """找到并打开串口，返回句柄。wait 秒内等不到就退出"""
    end = time.time() + wait
    while True:
        ports = glob.glob("/dev/cu.usbmodem*")
        if ports:
            try:
                fd = os.open(ports[0], os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
            except OSError:
                pass                           # 设备正在重新接入，再试
            else:
                tty.setraw(fd)
                attrs = termios.tcgetattr(fd)
                attrs[4] = attrs[5] = termios.B115200   # 原生 USB 串口下波特率只是形式
                termios.tcsetattr(fd, termios.TCSANOW, attrs)
                return fd
        if time.time() > end:
            sys.exit("没找到设备串口，请插上 USB 线")
        time.sleep(0.02)


def main():
    secs = float(sys.argv[1]) if len(sys.argv) > 1 else 10
    fd = open_port(0.2)
    decode = codecs.getincrementaldecoder("utf-8")(errors="replace")   # 一个汉字可能被拆在两次读取里
    end = time.time() + secs
    while time.time() < end:
        try:
            ready, _, _ = select.select([fd], [], [], 0.3)
            data = os.read(fd, 4096) if ready else None
        except OSError:
            data = b""
        if data:
            sys.stdout.write(decode.decode(data))
            sys.stdout.flush()
        elif data == b"":                      # 读取出错或者读到结束：设备断开了，等它回来换成新的句柄
            try:
                os.close(fd)
            except OSError:
                pass
            fd = open_port(WAIT)
    os.close(fd)


main()

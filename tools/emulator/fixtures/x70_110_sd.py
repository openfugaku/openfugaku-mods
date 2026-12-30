"""Whole X70 1.10 SD register driver calls, with explicit upstream inputs."""

def stock_command(caller, word, argument=0):
    pointer=0xc60000
    caller.h.load_ram(((pointer,b'\xff\xff\0\0'),))
    caller.call(0x97a3f8,(pointer,))
    caller.call(0x97a218,(argument&0xffff,))
    caller.call(0x97a240,(argument>>16,))
    result=caller.call(0x97a2bc,(word,))
    assert result['return_value']==0
    caller.call(0x9b0f8c,(pointer,))
    return int.from_bytes(caller.h.read(pointer,4),'little')


def select_card(caller):
    for word,argument in ((0,0),(0x081a0000,0x1aa),(0x371a0000,0),
            (0x29020000,0x41100000),(0x02090000,0),(0x031a0000,0),
            (0x09090000,0x1234<<16),(0x071b0000,0x1234<<16)):
        stock_command(caller,word,argument)

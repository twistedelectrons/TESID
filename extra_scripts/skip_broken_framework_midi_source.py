Import("env")


def skip_broken_framework_midi_source(node):
    path = node.srcnode().get_path().replace("\\", "/")
    if path.endswith("/cores/arduino/stm32/usb/midi/usbd_midi.c"):
        return None
    return node


env.AddBuildMiddleware(skip_broken_framework_midi_source, "*usbd_midi.c")

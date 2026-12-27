#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdarg.h>

#include <nes.h>
#include <ppu.h>
#include <cpu.h>
#include <cartridge.h>
#include <controller.h>

void die(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
    exit(1);
}

uint8_t nes_key_state(uint8_t b)
{
    (void)b;
    return 0;
}

uint8_t nes_key_state_ctrl2(uint8_t b)
{
    (void)b;
    return 0;
}

static void write_frame(const char *path, const nes_ppu_t *ppu)
{
    FILE *file = fopen(path, "wb");
    if (!file) {
        die("Could not open frame output: %s\n", path);
    }

    fprintf(file, "P6\n256 240\n255\n");
    for (int i = 0; i < 256 * 240; i++) {
        uint32_t pixel = ppu->screen_bitmap[i];
        fputc((pixel >> 16) & 0xff, file);
        fputc((pixel >> 8) & 0xff, file);
        fputc(pixel & 0xff, file);
    }
    fclose(file);
}

int main(int argc, char **argv)
{
    static nes_ppu_t ppu;
    static nes_cpu_t cpu;
    static nes_cartridge_t cart;
    static nes_mem_td memory = {0};
    uint32_t cpu_clocks = 0;
    uint32_t ppu_clocks = 0;
    uint32_t ppu_rest_clocks = 0;
    uint32_t ppu_clock_index = 0;
    uint8_t ppu_status = 0;
    int frames = 120;

    if (argc < 3 || argc > 4) {
        fprintf(stderr, "Usage: %s rom.nes frame.ppm [frames]\n", argv[0]);
        return 1;
    }
    if (argc == 4) {
        frames = atoi(argv[3]);
        if (frames < 1) {
            fprintf(stderr, "Frame count must be positive\n");
            return 1;
        }
    }

    nes_cart_init(&cart, &memory);
    if (nes_cart_load_rom(&cart, argv[1]) != 0) {
        return 1;
    }
    nes_cpu_init(&cpu, &memory);
    nes_cpu_reset(&cpu);
    nes_ppu_init(&ppu, &memory);

    for (int frame = 0; frame < frames; frame++) {
        for (;;) {
            cpu_clocks = 0;
            if (!ppu_rest_clocks) {
                if (memory.nmi_delay > 0) {
                    /* Immediate NMI waits until after the next instruction. */
                    memory.nmi_delay--;
                } else if (memory.nmi_pending || (ppu_status & PPU_STATUS_NMI)) {
                    memory.nmi_pending = 0;
                    ppu_status &= ~PPU_STATUS_NMI;
                    cpu_clocks += nes_cpu_nmi(&cpu);
                }
                cpu_clocks += nes_cpu_run(&cpu);
            }

            /* The PPU runs at three times the CPU clock rate. */
            ppu_clocks = (cpu_clocks * 3) + ppu_rest_clocks;
            ppu_status = 0;
            for (ppu_clock_index = 0; ppu_clock_index < ppu_clocks; ppu_clock_index++) {
                ppu_status |= nes_ppu_run(&ppu, cpu.num_cycles);
                if (ppu_status & PPU_STATUS_FRAME_READY) {
                    break;
                }
                ppu_rest_clocks = 0;
            }

            if (ppu_status & PPU_STATUS_FRAME_READY) {
                /* The dot that produced FRAME_READY has already run. */
                ppu_rest_clocks = ppu_clocks - ppu_clock_index - 1;
            } else {
                ppu_rest_clocks = 0;
            }

            if (ppu_status & PPU_STATUS_FRAME_READY) {
                break;
            }
        }
    }

    printf("TEST_STATUS %02x\n", memory.cpu_memory[0x6000]);
    printf("TEST_TEXT %s\n", (char *)&memory.cpu_memory[0x6004]);
    for (int table = 0; table < 4; table++) {
        printf("NAMETABLE %d\n", table);
        for (int row = 0; row < 30; row++) {
            for (int col = 0; col < 32; col++) {
                uint8_t c = memory.ppu_memory[PPU_MEM_NAME_TABLE0_OFFSET + table * 0x400 + row * 32 + col];
                putchar(c >= 32 && c < 127 ? c : '.');
            }
            putchar('\n');
        }
    }
    write_frame(argv[2], &ppu);
    return 0;
}

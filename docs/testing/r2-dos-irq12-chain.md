# DOS IRQ 12 chain check

Single host readings for record 0018, slice R2. From the repository
root, set PLATFORMDIR to the inputs from src/platform.commit and NASM
to the assembler directory on Windows. Set the image path to the
existing DOS PS/2 host build.

| Command | Exit | Observation |
| --- | ---: | --- |
| `python -B src/dos/test/isrchain.py --self-test --image "$image"` | 0 | The listing assembly matched RDCHDRV.SYS byte for byte. The IRQ 12 header began at 1CC3h and the resident cut was 2D25h. |
| DOS linked-image checks through `rdch_loader.check_images` | 0 | The IRQ 12 check ran before the linked core header and map checks. |

The modeled DOS vector calls installed RDCHDRV in both load orders.
The walk reached the BIOS through RDCHDRV and the sharing peer in
either order. It stopped at the peer when the peer was headerless.

The self-test assembled five temporary source copies. The checker
rejected a bad sharing signature, swapped INIT table entries, an INIT
branch over the table loop, a resident cut before irq_sp, and an omitted
predecessor segment store. Each failure matched the expected diagnostic.

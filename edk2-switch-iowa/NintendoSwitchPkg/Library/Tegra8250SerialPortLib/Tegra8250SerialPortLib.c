// Tegra8250SerialPortLib.c: Coreboot-ported serial library
// before I figuring out how to use the builtin 16550 serial library.

#include <PiDxe.h>

#include <Library/ArmLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/IoLib.h>
#include <Library/HobLib.h>
#include <Library/SerialPortLib.h>

#include "Serial.h"

static struct tegra210_uart * const uart_ptr = (void *) CONFIG_CONSOLE_SERIAL_TEGRA210_UART_ADDRESS;

static void tegra210_uart_tx_flush(void);
static int tegra210_uart_tst_byte(void);

static void tegra210_uarta_ensure_clock_and_pinmux(void)
{
	const UINT32 uarta_bit = (1U << 6); // CLK_L_UARTA
	UINT32 clk_enb = MmioRead32(0x60006010);
	UINT32 rst_dev = MmioRead32(0x60006004);
	UINT32 start_us;

	// Ensure UART1 (UART-A) pinmux matches hekate bdk/soc/pinmux.c
	MmioWrite32(0x700030E4, 0x00); // UART1_TX
	MmioWrite32(0x700030E8, 0x50); // UART1_RX: INPUT_ENABLE | TRISTATE
	MmioWrite32(0x700030EC, 0x00); // UART1_RTS
	MmioWrite32(0x700030F0, 0x50); // UART1_CTS: INPUT_ENABLE | TRISTATE

	if (((clk_enb & uarta_bit) == 0U) || ((rst_dev & uarta_bit) != 0U)) {
		MmioWrite32(0x60006300, uarta_bit); // RST_DEV_L_SET
		MmioWrite32(0x60006324, uarta_bit); // CLK_ENB_L_CLR
		MmioWrite32(0x60006178, 0x02U);     // CLK_SOURCE_UARTA: PLLP (408 MHz), div=2 (1+1)
		MmioWrite32(0x60006320, uarta_bit); // CLK_ENB_L_SET
		start_us = MmioRead32(0x60005010);
		while ((MmioRead32(0x60005010) - start_us) < 5U) {
		}
		MmioWrite32(0x60006304, uarta_bit); // RST_DEV_L_CLR
		(void)MmioRead32(0x60006004);
	}
}

static void tegra210_uart_init(void)
{
	// Use a hardcoded divisor for now (408 MHz / (16 * 115200) = 221).
	const unsigned divisor = 221;
	const UINT8 line_config = UART8250_LCR_WLS_8; // 8n1

	if ((UINTN)uart_ptr == 0x70006000) {
		tegra210_uarta_ensure_clock_and_pinmux();
	}

	tegra210_uart_tx_flush();

	// Disable interrupts.
	write8(&uart_ptr->ier, 0);
	// Force DTR and RTS to high.
	write8(&uart_ptr->mcr, UART8250_MCR_DTR | UART8250_MCR_RTS);
	// Set line configuration, access divisor latches.
	write8(&uart_ptr->lcr, UART8250_LCR_DLAB | line_config);
	// Set the divisor.
	write8(&uart_ptr->dll, divisor & 0xff);
	write8(&uart_ptr->dlm, (divisor >> 8) & 0xff);
	// Hide the divisor latches.
	write8(&uart_ptr->lcr, line_config);
	// Enable FIFOs, and clear receive and transmit.
	write8(&uart_ptr->fcr,
		UART8250_FCR_FIFO_EN |
		UART8250_FCR_CLEAR_RCVR |
		UART8250_FCR_CLEAR_XMIT);
}

static void tegra210_uart_tx_byte(unsigned char data)
{
	UINT32 timeout = 0x100000;
	while (!(read8(&uart_ptr->lsr) & UART8250_LSR_THRE)) {
		if (--timeout == 0) {
			return;
		}
	}
	write8(&uart_ptr->thr, data);
}

static void tegra210_uart_tx_flush(void)
{
	UINT32 timeout = 0x100000;
	while (!(read8(&uart_ptr->lsr) & UART8250_LSR_TEMT)) {
		if (--timeout == 0) {
			return;
		}
	}
}

static unsigned char tegra210_uart_rx_byte(void)
{
	if (!tegra210_uart_tst_byte())
		return 0;
	return read8(&uart_ptr->rbr);
}

static int tegra210_uart_tst_byte(void)
{
	return (read8(&uart_ptr->lsr) & UART8250_LSR_DR) == UART8250_LSR_DR;
}

RETURN_STATUS
EFIAPI
SerialPortInitialize
(
	VOID
)
{
	tegra210_uart_init();
	return RETURN_SUCCESS;
}

UINTN
EFIAPI
SerialPortWrite
(
	IN UINT8     *Buffer,
	IN UINTN     NumberOfBytes
)
{
	UINT8* CONST Final = &Buffer[NumberOfBytes];

	while (Buffer < Final)
	{
		tegra210_uart_tx_byte(*Buffer++);
	}

	return NumberOfBytes;
}

UINTN
EFIAPI
SerialPortRead
(
	OUT UINT8     *Buffer,
	IN  UINTN     NumberOfBytes
)
{
	UINTN  Result;

	if (NULL == Buffer) {
    	return 0;
  	}

	for (Result = 0; NumberOfBytes-- != 0; Result++, Buffer++) {
		//
    	// Wait for the serial port to have some data.
    	//
		while (tegra210_uart_tst_byte() == 0) {
		}
		
		//
    	// Read byte from the receive buffer.
    	//
    	*Buffer = read8(&uart_ptr->rbr);
	}

	return Result;
}

BOOLEAN
EFIAPI
SerialPortPoll
(
	VOID
)
{
	if (tegra210_uart_tst_byte() != 0) {
		return TRUE;
	}

	return FALSE;
}

RETURN_STATUS
EFIAPI
SerialPortSetControl
(
	IN UINT32 Control
)
{
	return RETURN_UNSUPPORTED;
}

RETURN_STATUS
EFIAPI
SerialPortGetControl
(
	OUT UINT32 *Control
)
{
	return RETURN_UNSUPPORTED;
}

RETURN_STATUS
EFIAPI
SerialPortSetAttributes
(
	IN OUT UINT64             *BaudRate,
	IN OUT UINT32             *ReceiveFifoDepth,
	IN OUT UINT32             *Timeout,
	IN OUT EFI_PARITY_TYPE    *Parity,
	IN OUT UINT8              *DataBits,
	IN OUT EFI_STOP_BITS_TYPE *StopBits
)
{
	return RETURN_UNSUPPORTED;
}

UINTN SerialPortFlush(VOID)
{
	tegra210_uart_tx_flush();
	return 0;
}

VOID
EnableSynchronousSerialPortIO(VOID)
{
	// Already synchronous
}
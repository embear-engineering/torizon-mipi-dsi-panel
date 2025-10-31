# SPDX-License-Identifier: GPL-2.0
#
# Makefile for EK79202 MIPI-DSI Panel Driver
#

obj-m := panel-ek79202-dsi.o

SRC := $(shell pwd)

all:
	$(MAKE) -C $(KERNEL_SRC) M=$(SRC) modules

modules_install:
	$(MAKE) -C $(KERNEL_SRC) M=$(SRC) modules_install

clean:
	$(MAKE) -C $(KERNEL_SRC) M=$(SRC) clean

.PHONY: all modules_install clean

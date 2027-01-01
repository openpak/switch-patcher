# OpenPak Switch Patcher — Borealis + deko3d + FFmpeg Setup Wizard & Diagnostics.
# Build the program with devkitA64:
#   podman run --rm -v "$PWD":/src -w /src docker.io/devkitpro/devkita64 make
# It reaches consoles only as the NSP (OpenPak eShop title 01FE000000000000): `make nsp`, on the
# workstation that holds the console keys, wraps switch-patcher.nro in it (tools/build-nsp.sh).
.SUFFIXES:

TARGET      := switch-patcher
BUILD       := build-switch
APP_VERSION ?= $(or $(shell git describe --tags --match 'v[0-9]*' 2>/dev/null | sed 's/^v//'),dev)
OPENPAK_SERVER ?= 145.241.199.19

.PHONY: all clean test brand-check nsp

all: romfs/ca.der
	@if [ -z "$(DEVKITPRO)" ]; then echo "DEVKITPRO is not set — build inside the devkitpro/devkita64 image" >&2; exit 1; fi
	cmake -B $(BUILD) -G Ninja \
		-DPLATFORM_SWITCH=ON \
		-DUSE_DEKO3D=ON \
		-DCMAKE_BUILD_TYPE=Release \
		-DOPENPAK_APP_VERSION="$(APP_VERSION)" \
		-DOPENPAK_SERVER="$(OPENPAK_SERVER)"
	cmake --build $(BUILD) --target switch_patcher_nro -j$$(nproc)

romfs/ca.der: romfs/ca.pem
	openssl x509 -in $< -outform DER -out $@

clean:
	@rm -rf build $(BUILD) $(TARGET).nro $(TARGET).elf $(TARGET).nacp

# The NSP the console installs: builds the program in the devkitA64 image, then packages it with
# hbstore-tools (needs ~/.switch/hbp.keys, so it runs on the workstation, never in CI).
# make nsp OUT=<dir> [APP_VERSION=x.y.z]
nsp:
	@tools/build-nsp.sh $(if $(OUT),--out "$(OUT)") $(if $(APP_VERSION),--version "$(APP_VERSION)")

# Runs on a PC, not the console: the toggle logic with a temp SD root.
# The test binaries go to $TMPDIR when it is set (CI and the workspace point it off the /tmp RAM disk).
TESTBIN ?= $(or $(TMPDIR),/tmp)
test:
	@cc -DOPENPAK_HOST_TEST -Wall -Wextra -Werror -o $(TESTBIN)/openpak_clock_test source/clockcheck_test.c && $(TESTBIN)/openpak_clock_test
	@cc -DOPENPAK_HOST_TEST -Wall -Wextra -Werror -o $(TESTBIN)/openpak_diag_test source/diagnostics_test.c source/clockcheck.c source/i18n.c && $(TESTBIN)/openpak_diag_test
	@cc -DOPENPAK_HOST_TEST -Wall -Wextra -Werror -o $(TESTBIN)/openpak_i18n_test source/i18n.c source/i18n_test.c && $(TESTBIN)/openpak_i18n_test
	@cc -DOPENPAK_HOST_TEST -o $(TESTBIN)/openpak_hosts_test source/hosts.c source/policy.c source/ceiling.c source/ed25519.c \
		source/ca.c source/hosts_test.c $(shell pkg-config --cflags --libs json-c) -lcrypto && $(TESTBIN)/openpak_hosts_test
	@cc -DOPENPAK_HOST_TEST -Wall -Wextra -o $(TESTBIN)/openpak_ceiling_test source/hosts.c source/policy.c source/ceiling.c \
		source/ed25519.c source/ceiling_test.c $(shell pkg-config --cflags --libs json-c) -lcrypto && $(TESTBIN)/openpak_ceiling_test
	@cc -DOPENPAK_HOST_TEST -o $(TESTBIN)/openpak_it_test source/installtrust.c source/installtrust_test.c && $(TESTBIN)/openpak_it_test
	@cc -Wall -Wextra -o $(TESTBIN)/openpak_report_test source/report.c source/report_test.c \
		$(shell pkg-config --cflags --libs json-c) && $(TESTBIN)/openpak_report_test
	@cc -Wall -Wextra -Werror -o $(TESTBIN)/openpak_ksp_test source/ksp.c source/ksp_test.c -lcrypto && $(TESTBIN)/openpak_ksp_test
	@cc -DOPENPAK_HOST_TEST -Wall -Wextra -Werror -o $(TESTBIN)/openpak_nssettings_test source/nssettings.c source/nssettings_test.c \
		source/hosts.c source/policy.c source/ceiling.c source/ed25519.c source/ca.c \
		$(shell pkg-config --cflags --libs json-c) -lcrypto && $(TESTBIN)/openpak_nssettings_test
	@python3 tools/test-patches.py
	@python3 tools/test-home-badges.py
	@c++ -std=c++17 -O2 -Wall -Wextra -Werror -o $(TESTBIN)/openpak_qlaunch_brand_test tools/test-qlaunch-brand.cpp && $(TESTBIN)/openpak_qlaunch_brand_test
	@python3 tools/test-system.py

# Developer check: re-renders SVGs via rsvg-convert + Pillow to verify romfs/qlaunch_brand.bin matches.
brand-check:
	@python3 tools/render-qlaunch-brand.py --check

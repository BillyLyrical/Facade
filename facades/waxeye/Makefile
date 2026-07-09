WXDIR = $(HOME)/dev/wxWidgets
WXCFG = $(WXDIR)/build-gtk/wx-config
NNGDIR = $(HOME)/dev/nng

CXX = $(shell $(WXCFG) --cxx)
CXXFLAGS = $(shell $(WXCFG) --cxxflags) -O2 -Wall \
           -I../.. -I../../masque/src/com -I../../masque/src/face -I../../masque/src/masqued/parse \
           -I$(NNGDIR)/include/nng
LDFLAGS = $(shell $(WXCFG) --libs) \
          -L../../masque/src/face -lmasque-face \
          -L../../masque/src/com -lipc \
          -L$(NNGDIR)/build -lnng -lpthread

SRCS = main.c surface.c dispatch.c signals.c \
       widgets/window.c widgets/box.c widgets/label.c widgets/button.c \
       widgets/entry.c widgets/textarea.c widgets/checkbox.c widgets/radio.c \
       widgets/combobox.c widgets/progressbar.c widgets/slider.c widgets/stepper.c \
       widgets/spacer.c widgets/separator.c widgets/link.c widgets/image.c \
       widgets/scrolled.c widgets/notebook.c widgets/grid.c \
       widgets/menu.c widgets/toolbar.c

OBJS = $(SRCS:.c=.o)

TARGET = waxeye

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CXX) -o $@ $(OBJS) $(LDFLAGS)

%.o: %.c
	$(CXX) $(CXXFLAGS) -c -o $@ $<

clean:
	rm -f $(OBJS) $(TARGET)

.PHONY: all clean

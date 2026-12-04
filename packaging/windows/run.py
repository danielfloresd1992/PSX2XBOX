"""Arranque de PSX2XBOX desde la instalación de Windows."""
import os, sys
here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
from psx2xbox.__main__ import main
main()

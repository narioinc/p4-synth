"""Refills all copper zones on a KiCad 9 board via pcbnew.ZONE_FILLER and saves in place."""
import sys
import warnings

warnings.filterwarnings("ignore")
import pcbnew

for pcb_path in sys.argv[1:]:
    board = pcbnew.LoadBoard(pcb_path)
    filler = pcbnew.ZONE_FILLER(board)
    filler.Fill(board.Zones())
    board.Save(pcb_path)
    print(f"Refilled {len(board.Zones())} zone(s) -> {pcb_path}")

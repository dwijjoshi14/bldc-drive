#!/usr/bin/env python3
"""Regenerate the animated simulation figure from the committed run data."""
import pathlib
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.animation import FuncAnimation, PillowWriter
ROOT=pathlib.Path(__file__).resolve().parent.parent
plt.rcParams.update({"figure.facecolor":"#111318","axes.facecolor":"#111318","text.color":"#f2f2f2","axes.edgecolor":"#555","axes.labelcolor":"#f2f2f2","xtick.color":"#bbb","ytick.color":"#bbb","font.size":10})
RED="#e63946"; TEAL="#2ec4b6"; AMBER="#f4a261"; SKY="#6cb4ee"
def save(fig,update,frames,out,fps=12):
    anim=FuncAnimation(fig,update,frames=frames,interval=1000//fps)
    out.parent.mkdir(parents=True,exist_ok=True)
    anim.save(out,writer=PillowWriter(fps=fps)); print("wrote",out)
def idx(n,frames): return max(2,int(n*(frames+1)/FRAMES))
FRAMES=44

import csv
def load(name):
    rows=list(csv.DictReader(open(ROOT/"docs/data"/name)))
    return {k:[float(r[k]) for r in rows] for k in rows[0]}
sp=load("speed_step.csv"); ft=load("fault_trip.csv"); ft["peak_current_a"]=[v/1000 for v in ft["peak_current_ma"]]
fig,(a1,a2)=plt.subplots(1,2,figsize=(8,3.4))
fig.suptitle("BLDC FOC simulation: speed step and fault trip")
for ax in (a1,a2): ax.grid(alpha=.25)
a1.set(xlabel="time (ms)",ylabel="speed (rpm)",xlim=(0,max(sp["time_ms"])),ylim=(0,1150))
a2.set(xlabel="period",ylabel="peak current (A)",xlim=(0,max(ft["period"])),ylim=(0,max(ft["peak_current_a"])*1.15))
l1,=a1.plot([],[],color=RED,lw=2); l1r,=a1.plot([],[],color=SKY,lw=1,ls="--")
l2,=a2.plot([],[],color=AMBER,lw=2)
def update(f):
    i=idx(len(sp["time_ms"]),f); l1.set_data(sp["time_ms"][:i],sp["speed_rpm"][:i]); l1r.set_data(sp["time_ms"][:i],sp["ref_rpm"][:i])
    j=idx(len(ft["period"]),f); l2.set_data(ft["period"][:j],ft["peak_current_a"][:j])
    return l1,l1r,l2
save(fig,update,FRAMES,ROOT/"docs/simulation.gif")

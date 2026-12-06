/* bouncing_box: a ball with gravity bouncing in a box, drawn with the
 * freedraw graph type of Wagner's graph library (libgraph, in src/ of this
 * repository). Its menu sets gravity, time step, radius and
 * elasticity; "Pause" starts / stops the simulation.
 *
 * Own code, written for the libnativegui port of libgraph (not one of the
 * listings of Wagner's lecture notes; see README.md for those). */
#include <stdio.h>
#include <stdlib.h>
#include <math.h>

#ifdef _WIN32
#include <windows.h>
#define sleep(x) Sleep((x)*1000)
#else
#include <unistd.h>
#endif

#include "mygraph.h"

/* Physics parameters */
double g = 9.81;
double dt = 0.01;
double radius = 15.0;
double elastic_coeff = 0.95;  /* Restitution coefficient */

/* Particle state */
double x = 100.0;
double y = 150.0;
double vx = 120.0;
double vy = 0.0;

/* Box boundaries */
double box_width = 400.0;
double box_height = 300.0;

int paused = 1;

void Draw(int xdim, int ydim) {
    /* Scale coordinates to window dimensions */
    double scale_x = xdim / box_width;
    double scale_y = ydim / box_height;
    
    /* Draw boundary box (white lines) */
    mydrawline(1, 0, 0, xdim, 0);
    mydrawline(1, xdim, 0, xdim, ydim);
    mydrawline(1, xdim, ydim, 0, ydim);
    mydrawline(1, 0, ydim, 0, 0);
    
    /* Draw particle (green circle) */
    int px = (int)(x * scale_x);
    int py = (int)(y * scale_y);
    int pr = (int)(radius * (scale_x + scale_y) / 2.0);
    mycircle(3, px, py, pr);
    
    /* Draw velocity vector (red line) */
    int pvx = (int)((x + vx * 0.1) * scale_x);
    int pvy = (int)((y + vy * 0.1) * scale_y);
    mydrawline(2, px, py, pvx, pvy);
    
    /* Draw some status text */
    myselectfont(0, "Status", xdim * 0.03);
    char buf[100];
    sprintf(buf, "Position: (%.1f, %.1f) Speed: %.1f", x, y, sqrt(vx*vx + vy*vy));
    mytext(1, 10, ydim - 20, buf, 1);
}

void ResetBall(void) {
    x = box_width / 2.0;
    y = box_height - radius - 10.0;
    vx = 150.0;
    vy = 0.0;
}

int main(void) {
    int done = 0;
    
    AddFreedraw("Bouncing Ball Box", &Draw);
    
    StartMenu("Bouncing Ball", 1);
    DefineDouble("Gravity", &g);
    DefineDouble("Time Step", &dt);
    DefineDouble("Radius", &radius);
    DefineDouble("Elasticity", &elastic_coeff);
    DefineFunction("Reset Ball", &ResetBall);
    DefineGraph(freedraw_, "Physics View");
    DefineBool("Pause", &paused);
    DefineBool("Done", &done);
    EndMenu();

    ResetBall();

    while (!done) {
        Events(1);
        
        if (!paused) {
            /* Apply gravity */
            vy -= g * dt * 10.0; /* scaled for visual purposes */
            
            /* Update position */
            x += vx * dt * 10.0;
            y += vy * dt * 10.0;
            
            /* Collision checks with restitution */
            double xmin = radius;
            double xmax = box_width - radius;
            double ymin = radius;
            double ymax = box_height - radius;
            
            if (x < xmin) {
                x = xmin + (xmin - x);
                vx = -vx * elastic_coeff;
            } else if (x > xmax) {
                x = xmax - (x - xmax);
                vx = -vx * elastic_coeff;
            }
            
            if (y < ymin) {
                y = ymin + (ymin - y);
                vy = -vy * elastic_coeff;
            } else if (y > ymax) {
                y = ymax - (y - ymax);
                vy = -vy * elastic_coeff;
            }
        }
        
        DrawGraphs();
        sleep(0); /* High frame rate */
    }
    return 0;
}

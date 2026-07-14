#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <SDL3_image/SDL_image.h>
#include <SDL3_ttf/SDL_ttf.h>

#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <string>

// Window
const int WINDOW_WIDTH = 1024;	 // window width in pixels
const int WINDOW_HEIGHT = 600;	 // window height in pixels

// Speeds(pixels per frame)
const float PLAYER_SPEED = 5.0f;	// pixels per frame
const float LASER_SPEED = 12.0f;	// pixels per frame
const float RABBIT_MIN_SPEED = 2.0f;
const float RABBIT_MAX_SPEED = 5.0f;

// Pool sizes
const int MAX_LASERS = 3;
const int MAX_RABBITS = 12;

// Scoring
const int START_LIVES = 3;
const int POINTS_PER_HIT = 10;

// --- Game data structures ----------------------------------------------
struct Player
{
	float x, y; // position
	float w, h; // width and height
	int lives;  // number of lives
};

struct Laser
{
	float x, y; // position	
	bool active; // is the laser currently active (fired)
};

struct Rabbit
{
	float x, y; // position
	float w, h; // width and height
	float speed; // speed of the rabbit
	bool active; // is the rabbit currently active (on screen)
};

// A loaded sound effect plus the audio stream we push it through.
// Each sound has its own stream so they can play independently.
struct Sound 
{
	SDL_AudioStream* stream;
	Uint8* buf;
	Uint32 len;
};


// --- Small helper functions --------------------------------------------
// Do two axis-aligned rectangles overlap? (AABB collision detection)
bool rectsOverlap(float ax, float ay, float aw, float ah, float bx, float by, float bw, float bh)
{
	return (ax < bx + bw && ax + aw > bx && ay < by + bh && ay + ah > by);
}

// Random float between lo and hi
float randRange(float lo, float hi)
{
	float t = (float)rand() / (float)RAND_MAX; // random float between 0 and 1
	return lo + t * (hi - lo);
}

// Load a WAV file and wire it up to an audio device stream so that
// calling playSound() will mix it onto the default playback device.
Sound loadSound(const char* path) 
{
	Sound s = { nullptr, nullptr, 0 };
	SDL_AudioSpec spec;
	if (!SDL_LoadWAV(path, &spec, &s.buf, &s.len))
	{
		SDL_Log("Failed to load WAV %s: %s", path, SDL_GetError());
		return s;
	}

	// A NULL callback means we'll feed the stream manually with PutData
	s.stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
	if (s.stream)
	{
		// Streams start paused; resume so audio actually plays.
		SDL_ResumeAudioStreamDevice(s.stream);
	}
	else
	{
		SDL_Log("Failed to open audio stream for %s: %s", path, SDL_GetError());
	}
	return s;
}

// Trigger a sound. Clearing first means rapid repeats restart the clip
// instead of queuing up a long backlog.
void playSound(const Sound& s) 
{
	if (!s.stream) return;

	SDL_ClearAudioStream(s.stream); // clear any old data
	SDL_PutAudioStreamData(s.stream, s.buf, (int)s.len); // queue the sound data to play
}

// Render a UTF-8 string to a fresh texture. Caller must SDL_DestroyTexture() it when done.
SDL_Texture* makeTextTexture(SDL_Renderer* r, TTF_Font* f, const char* text, SDL_Color color, int* outW, int* outH) 
{
	SDL_Surface* surf = TTF_RenderText_Blended(f, text, 0, color);
	if (!surf) return nullptr;
	SDL_Texture* tex = SDL_CreateTextureFromSurface(r, surf);
	if (outW) *outW = surf->w;
	if (outH) *outH = surf->h;
	SDL_DestroySurface(surf);
	return tex;
}

// Convenience: build texture, draw at (x,y), throw it away.
// File for a tutorial; in a real game you'd cache these.
void drawText(SDL_Renderer* r, TTF_Font* f, const char* text, int x, int y, SDL_Color color) 
{
	int w = 0, h = 0;
	SDL_Texture* tex = makeTextTexture(r, f, text, color, &w, &h);
	if(!tex) return;
	SDL_FRect dst = { (float)x, (float)y, (float)w, (float)h };
	SDL_RenderTexture(r, tex, nullptr, &dst);
	SDL_DestroyTexture(tex);
}

// Place a rabbit just off the right edge at a random height and speed
void spawnRabbit(Rabbit& rb)
{
	rb.w = 48.0f;
	rb.h = 48.0f;
	rb.x = (float)WINDOW_WIDTH + randRange(0.0f, 200.0f); // stagger spawns
	rb.y = randRange(0.0f, (float)(WINDOW_HEIGHT - (int)rb.h)); // random y position within window
	rb.speed = randRange(RABBIT_MIN_SPEED, RABBIT_MAX_SPEED);
	rb.active = true;
}

// Reset everything back to a fresh game
void resetGame(Player& p, Laser lasers[], Rabbit rabbits[], int& score)
{
	// Reset player position and lives
	p.w = 64.0f;
	p.h = 48.0f;
	p.x = 40.0f;
	p.y = (WINDOW_HEIGHT - p.h) * 0.5f;
	p.lives = START_LIVES;

	// Reset all lasers and rabbits, in the pools, to inactive
	for (int i = 0; i < MAX_LASERS; ++i) lasers[i].active = false;
	for (int i = 0; i < MAX_RABBITS; ++i) rabbits[i].active = false;

	// Reset score
	score = 0;
}

// =======================================================================
//                                 MAIN
// =======================================================================
int main(int argc, char* argv[])
{
	// Initialize SDL
	if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO))
	{
		SDL_Log("SDL_Init failed: %s", SDL_GetError());
		return 1;
	}
	if (!TTF_Init())
	{
		SDL_Log("TTF_Init failed: %s", SDL_GetError());
		return 1;
	}
	SDL_Window* window = SDL_CreateWindow(
		"Pre-OOP Shooter",
		WINDOW_WIDTH, WINDOW_HEIGHT,
		0 // flags: 0 means a plain default window
	);
	SDL_Renderer* renderer = SDL_CreateRenderer(window, nullptr);
	if (!window || !renderer)
	{
		SDL_Log("Failed to create window/renderer: %s", SDL_GetError());
		return 1;
	}

	// --- Load assets ----------------------------------------------------
	SDL_Texture* playerTex = IMG_LoadTexture(renderer, "Assets/Images/player_ship.png");
	SDL_Texture* rabbitTex = IMG_LoadTexture(renderer, "Assets/Images/alien_rabbit.png");
	TTF_Font* font = TTF_OpenFont("Assets/Fonts/RobotoMono-Light.ttf", 22);

	Sound shootSnd = loadSound("Assets/Sounds/shooot.wav");
	Sound hitSnd = loadSound("Assets/Sounds/hit_alien.wav");
	Sound crashSnd = loadSound("Assets/Sounds/player_crash.wav");

	if (!playerTex || !rabbitTex || !font)
	{
		SDL_Log("Failed to load an asset: %s", SDL_GetError());
		return 1;
	}

	// --- Game state -----------------------------------------------------
	// Seed the random number generator with the current time
	srand((unsigned int)time(nullptr));

	// Initial game state
	Player player;
	Laser lasers[MAX_LASERS];
	Rabbit rabbits[MAX_RABBITS];
	int score = 0;
	int highScore = 0;
	bool gameOver = false;

	// Reset the game to its initial state
	resetGame(player, lasers, rabbits, score);

	// Used to throttle space-bar firing so holding it doesn't empty the
	// pool instantly. We track whether space was already down last frame.
	bool spaceWasDown = false; 

	Uint64 lastTime = SDL_GetTicks(); // get the current time in milliseconds

	// --- Main Game Loop ------------------------------------------------------
	bool running = true;	
	while (running)
	{
		// -- Event handling --
		SDL_Event event;
		while (SDL_PollEvent(&event))
		{
			if (event.type == SDL_EVENT_QUIT)
			{
				running = false;
			}

			if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE)
			{
				running = false;
			}

			// Reset the game if it's over and the player presses 'R'
			if (gameOver && event.key.key == SDLK_R)
			{
				resetGame(player, lasers, rabbits, score);
				gameOver = false;
			}
		}

		// SDL_GetKeyboardState returns the current "is-down" state for
		// every key; great for smooth movement input.
		const bool* keys = SDL_GetKeyboardState(nullptr);

		if (!gameOver)
		{
			// -----------------------------------------------
			// Updating the Player and Firing
			// -----------------------------------------------
			// -- Player movement (WASD) --
			if (keys[SDL_SCANCODE_W]) player.y -= PLAYER_SPEED; // move up
			if (keys[SDL_SCANCODE_S]) player.y += PLAYER_SPEED; // move down
			if (keys[SDL_SCANCODE_A]) player.x -= PLAYER_SPEED; // move left
			if (keys[SDL_SCANCODE_D]) player.x += PLAYER_SPEED; // move right

			// Clamp player inside the screen.
			if (player.x < 0) player.x = 0;
			if (player.y < 0) player.y = 0;
			if (player.x + player.w > WINDOW_WIDTH) player.x = WINDOW_WIDTH - player.w;
			if (player.y + player.h > WINDOW_HEIGHT) player.y = WINDOW_HEIGHT - player.h;

			// Fire on the rising edge of SPACE
			bool spaceDown = keys[SDL_SCANCODE_SPACE];
			if (spaceDown && !spaceWasDown)
			{
				// Fire a laser from the player's position
				for (int i = 0; i < MAX_LASERS; i++)
				{
					// Find the first inactive laser in the pool and activate it
					if (!lasers[i].active)
					{
						lasers[i].active = true;
						lasers[i].x = player.x + player.w; // start at the nose of ship
						lasers[i].y = player.y + player.h * 0.5f; // start at the vertical center of the player, mid-height
						playSound(shootSnd); // play the shooting sound effect
						break; // only fire one laser per key press
					}
				}
			}
			spaceWasDown = spaceDown; // update the previous state of the space key

			// -----------------------------------------------
			// Updating the Lasers
			// -----------------------------------------------
			// Move every active laser
			for (int i = 0; i < MAX_LASERS; i++)
			{
				if (!lasers[i].active) continue;

				// move the laser to the right
				lasers[i].x += LASER_SPEED;

				// Deactivate the laser if it goes off the screen
				if (lasers[i].x > WINDOW_WIDTH) lasers[i].active = false;
			}

			// -----------------------------------------------
			// Spawning and Updating the Rabbits
			// -----------------------------------------------
			// Each frame, try to top up the rabbit pool by spawning one
			// into the first inactive slot we can find. This will keep the number of rabbits on screen at a maximum of MAX_RABBITS.
			for (int i = 0; i < MAX_RABBITS; i++)
			{
				// If we find an inactive rabbit, spawn it and break out of the loop
				if (!rabbits[i].active)
				{
					spawnRabbit(rabbits[i]);
					break;
				}
			}

			// Move every active rabbit left across the screen
			for (int i = 0; i < MAX_RABBITS; i++)
			{
				if (!rabbits[i].active) continue;

				// move the rabbit to the left
				rabbits[i].x -= rabbits[i].speed;

				// deactivate if off screen (left edge)
				if (rabbits[i].x + rabbits[i].w < 0) rabbits[i].active = false;
			}

			// -----------------------------------------------
			// Collision: Lasers vs Rabbits
			// -----------------------------------------------
			// Check every active laser in the laser pool, against every active rabbit for collisions
			for (int i = 0; i < MAX_LASERS; i++)
			{
				if (!lasers[i].active) continue;

				float lw = 16.0f; // visible length of the laser beam
				float lh = 2.0f;  // visible height of the laser beam
				float lx = lasers[i].x - lw; // laser's x position is at the tip of the beam, so we need to offset it by its width
				float ly = lasers[i].y - 1.0f; // laser's y position is at the center of the beam, so we need to offset it by half its height

				// Check this laser against every rabbit in the rabbit pool for collisions
				for (int j = 0; j < MAX_RABBITS; ++j)
				{
					if (!rabbits[j].active) continue;

					// Check for overlap between the laser and the rabbit
					if (rectsOverlap(lx, ly, lw, lh,
						rabbits[j].x, rabbits[j].y,
						rabbits[j].w, rabbits[j].h))
					{
						rabbits[j].active = false; // deactivate the rabbit
						lasers[i].active = false; // deactivate the laser
						score += POINTS_PER_HIT; // increase the score
						playSound(hitSnd); // play the hit sound effect	
						break; // this laser is done; move to the next one
					}
				}
			}

			// -----------------------------------------------
			// Collision: Players vs Rabbits
			// -----------------------------------------------
			// Check every active rabbit in the rabbit pool for collisions with the player
			for (int j = 0; j < MAX_RABBITS; j++)
			{
				if (!rabbits[j].active) continue;

				// Check for overlap between the player and the rabbit
				if (rectsOverlap(player.x, player.y, player.w, player.h,
					rabbits[j].x, rabbits[j].y,
					rabbits[j].w, rabbits[j].h))
				{
					// Collision detected: deactivate the rabbit and reduce player's lives
					rabbits[j].active = false;
					player.lives -= 1; // lose a life
					playSound(crashSnd); // play the crash sound effect

					// Check if the player has run out of lives
					if (player.lives <= 0)
					{
						gameOver = true;
						if (score > highScore)
						{
							highScore = score;
						}
					}
				}
			}
		} // end of !gameOver

		// -- Delta time --
		//Uint64 now = SDL_GetTicks();
		//float deltaTime = (now - lastTime) / 1000.0f; // seconds
		//lastTime = now;


		// -----------------------------------------------
		// Rendering
		// -----------------------------------------------
		// Clear to a dark space-blue
		SDL_SetRenderDrawColor(renderer, 10, 10, 30, 255);		
		SDL_RenderClear(renderer);

		// Player ship
		SDL_FRect playerDst = { player.x, player.y, player.w, player.h };
		SDL_RenderTexture(renderer, playerTex, nullptr, &playerDst);

		// Lasers - bright green line primitives
		SDL_SetRenderDrawColor(renderer, 80, 255, 80, 255);
		for (int i = 0; i < MAX_LASERS; ++i)
		{
			// Only render active lasers
			if (!lasers[i].active) continue;

			// Draw a line representing the laser beam
			SDL_RenderLine(renderer,
				lasers[i].x - 16.0f, lasers[i].y,
				lasers[i].x, lasers[i].y);
		}

		// Rabbits
		SDL_SetRenderDrawColor(renderer, 200, 60, 60, 255);
		for (int i = 0; i < MAX_RABBITS; ++i)
		{
			// Only render active rabbits
			if (!rabbits[i].active) continue;

			// Draw a rectangle representing the rabbit
			SDL_FRect rabbitRect = { rabbits[i].x, rabbits[i].y, rabbits[i].w, rabbits[i].h };
			SDL_RenderTexture(renderer, rabbitTex, nullptr, &rabbitRect);
		}

		// HUD text (lives / score / high score)
		SDL_Color white = { 255, 255, 255, 255 };
		char buf[64];
		SDL_snprintf(buf, sizeof(buf), "Lives: %d", player.lives);
		drawText(renderer, font, buf, 10, 8, white);

		SDL_snprintf(buf, sizeof(buf), "Score: %d", score);
		drawText(renderer, font, buf, 200, 8, white);

		SDL_snprintf(buf, sizeof(buf), "High: %d", highScore);
		drawText(renderer, font, buf, 400, 8, white);

		// Game-over overlay
		if (gameOver)
		{
			SDL_Color yellow = {255, 230, 80, 255};
			drawText(renderer, font, "GAME OVER", WINDOW_WIDTH / 2 - 60, WINDOW_HEIGHT / 2 - 30, yellow);
			drawText(renderer, font, "Press R to Restart", WINDOW_WIDTH / 2 - 110, WINDOW_HEIGHT / 2 + 5, white);
		}

		// Present the rendered frame
		SDL_RenderPresent(renderer);

		// Delay to cap the frame rate (approximately 60 FPS)
		SDL_Delay(16);
	} // end of main game loop

	// --- Cleanup --------------------------------------------------------
	if (shootSnd.stream) SDL_DestroyAudioStream(shootSnd.stream);
	if (hitSnd.stream)   SDL_DestroyAudioStream(hitSnd.stream);
	if (crashSnd.stream) SDL_DestroyAudioStream(crashSnd.stream);
	if (shootSnd.buf)    SDL_free(shootSnd.buf);
	if (hitSnd.buf)      SDL_free(hitSnd.buf);
	if (crashSnd.buf)    SDL_free(crashSnd.buf);

	SDL_DestroyTexture(playerTex);
	SDL_DestroyTexture(rabbitTex);
	TTF_CloseFont(font);

	SDL_DestroyRenderer(renderer);
	SDL_DestroyWindow(window);

	TTF_Quit();
	SDL_Quit();

	return 0;
}
/*
** sdl_input.c -- keyboard and mouse for the SDL2 port (macOS and Linux).
**
** NOT part of id's Return to Castle Wolfenstein.  Replaces the X11 event code in
** unix/linux_glimp.c (XLateKey, HandleEvents, IN_*).  Same behavior:
** the mouse is grabbed (relative mode) while the window has focus, except
** when the console is down in a window; key repeats are dropped while in the
** 3D game; characters are queued as SE_CHAR (backspace as ^H, ctrl+letter as
** control codes, as XLookupString returns them).
**
** Port additions: the key left of "1" (scancode GRAVE, e.g. "§" on Swedish
** Mac keyboards) always toggles the console, Cmd/Alt+Enter toggles
** fullscreen (r_fullscreen + vid_restart, like cl_keys.c does on Linux),
** Cmd+Q quits on macOS.
**
** This program is free software; you can redistribute it and/or modify it
** under the terms of the GNU General Public License version 3 or later.
*/

#include <SDL.h>

#include "../client/client.h"
#include "sdl_local.h"

#ifdef __linux__
cvar_t			*in_subframe;	// referenced by unix/unix_shared.c:Sys_XTimeToSysTime (X11 only)
#endif
static cvar_t	*in_mouse;
static cvar_t	*in_nograb;
static qboolean	mouse_active;
static qboolean	in_inited;
static qboolean	skip_text;		// drop the text of the console key

static int IN_TranslateKey( const SDL_Keysym *ks ) {
	SDL_Keycode sym = ks->sym;

	if ( ks->scancode == SDL_SCANCODE_GRAVE ) {
		return '`';		// console, whatever the layout prints on this key
	}

	switch ( sym ) {
	case SDLK_PAGEUP:		return K_PGUP;
	case SDLK_KP_9:			return K_KP_PGUP;
	case SDLK_PAGEDOWN:		return K_PGDN;
	case SDLK_KP_3:			return K_KP_PGDN;
	case SDLK_KP_7:			return K_KP_HOME;
	case SDLK_HOME:			return K_HOME;
	case SDLK_KP_1:			return K_KP_END;
	case SDLK_END:			return K_END;
	case SDLK_KP_4:			return K_KP_LEFTARROW;
	case SDLK_LEFT:			return K_LEFTARROW;
	case SDLK_KP_6:			return K_KP_RIGHTARROW;
	case SDLK_RIGHT:		return K_RIGHTARROW;
	case SDLK_KP_2:			return K_KP_DOWNARROW;
	case SDLK_DOWN:			return K_DOWNARROW;
	case SDLK_KP_8:			return K_KP_UPARROW;
	case SDLK_UP:			return K_UPARROW;
	case SDLK_ESCAPE:		return K_ESCAPE;
	case SDLK_KP_ENTER:		return K_KP_ENTER;
	case SDLK_RETURN:		return K_ENTER;
	case SDLK_TAB:			return K_TAB;
	case SDLK_F1:			return K_F1;
	case SDLK_F2:			return K_F2;
	case SDLK_F3:			return K_F3;
	case SDLK_F4:			return K_F4;
	case SDLK_F5:			return K_F5;
	case SDLK_F6:			return K_F6;
	case SDLK_F7:			return K_F7;
	case SDLK_F8:			return K_F8;
	case SDLK_F9:			return K_F9;
	case SDLK_F10:			return K_F10;
	case SDLK_F11:			return K_F11;
	case SDLK_F12:			return K_F12;
	case SDLK_F13:			return K_F13;
	case SDLK_F14:			return K_F14;
	case SDLK_F15:			return K_F15;
	case SDLK_BACKSPACE:	return K_BACKSPACE;
	case SDLK_KP_PERIOD:	return K_KP_DEL;
	case SDLK_DELETE:		return K_DEL;
	case SDLK_PAUSE:		return K_PAUSE;
	case SDLK_LSHIFT:
	case SDLK_RSHIFT:		return K_SHIFT;
	case SDLK_LCTRL:
	case SDLK_RCTRL:		return K_CTRL;
	case SDLK_LALT:
	case SDLK_RALT:			return K_ALT;
	case SDLK_LGUI:
	case SDLK_RGUI:			return K_COMMAND;
	case SDLK_CAPSLOCK:		return K_CAPSLOCK;
	case SDLK_KP_5:			return K_KP_5;
	case SDLK_INSERT:		return K_INS;
	case SDLK_KP_0:			return K_KP_INS;
	case SDLK_KP_MULTIPLY:	return K_KP_STAR;
	case SDLK_KP_PLUS:		return K_KP_PLUS;
	case SDLK_KP_MINUS:		return K_KP_MINUS;
	case SDLK_KP_DIVIDE:	return K_KP_SLASH;
	case SDLK_KP_EQUALS:	return K_KP_EQUALS;
	case SDLK_NUMLOCKCLEAR:	return K_KP_NUMLOCK;
	case SDLK_SPACE:		return K_SPACE;
	default:
		break;
	}

	if ( sym > 0 && sym < 128 ) {
		if ( sym >= 'A' && sym <= 'Z' ) {
			sym = sym - 'A' + 'a';
		}
		return sym;
	}

	// non-ASCII keys of the layout (e.g. "å", "ö"): use the US position so
	// they can still be bound
	switch ( ks->scancode ) {
	case SDL_SCANCODE_LEFTBRACKET:	return '[';
	case SDL_SCANCODE_RIGHTBRACKET:	return ']';
	case SDL_SCANCODE_SEMICOLON:	return ';';
	case SDL_SCANCODE_APOSTROPHE:	return '\'';
	case SDL_SCANCODE_BACKSLASH:	return '\\';
	case SDL_SCANCODE_NONUSBACKSLASH: return '\\';
	case SDL_SCANCODE_MINUS:		return '-';
	case SDL_SCANCODE_EQUALS:		return '=';
	case SDL_SCANCODE_COMMA:		return ',';
	case SDL_SCANCODE_PERIOD:		return '.';
	case SDL_SCANCODE_SLASH:		return '/';
	default:
		return 0;
	}
}

static void IN_ActivateMouse( void ) {
	if ( !in_mouse || !in_mouse->integer || in_nograb->integer || mouse_active ) {
		return;
	}
	if ( SDL_SetRelativeMouseMode( SDL_TRUE ) == 0 ) {
		mouse_active = qtrue;
	}
}

static void IN_DeactivateMouse( void ) {
	if ( !mouse_active ) {
		return;
	}
	SDL_SetRelativeMouseMode( SDL_FALSE );
	mouse_active = qfalse;
}

void IN_Init( void ) {
	Com_Printf( "\n------- Input Initialization -------\n" );
	in_mouse = Cvar_Get( "in_mouse", "1", CVAR_ARCHIVE );
	// developer feature, allows to break without loosing mouse pointer
	in_nograb = Cvar_Get( "in_nograb", "0", 0 );

	SDL_StartTextInput();
	in_inited = qtrue;
	Com_Printf( "------------------------------------\n" );
}

void IN_Shutdown( void ) {
	IN_DeactivateMouse();
	in_inited = qfalse;
}

/*
** IN_Frame -- grab the mouse while playing (same rule as unix/linux_glimp.c)
*/
void IN_Frame( void ) {
	if ( !in_inited || !GLimp_GetWindow() ) {
		return;
	}
	if ( !GLimp_WindowFocused() || GLimp_WindowHidden() ) {
		IN_DeactivateMouse();
		return;
	}
	if ( ( cls.keyCatchers & KEYCATCH_CONSOLE ) && !Cvar_VariableIntegerValue( "r_fullscreen" ) ) {
		// temporarily deactivate if not in the game and running on the desktop
		IN_DeactivateMouse();
		return;
	}
	IN_ActivateMouse();
}

static void IN_QueueText( const char *text ) {
	const unsigned char *s = (const unsigned char *) text;

	while ( *s ) {
		int c = *s++;

		if ( c >= 0xc0 && c <= 0xc3 && ( *s & 0xc0 ) == 0x80 ) {
			c = ( ( c & 0x1f ) << 6 ) | ( *s++ & 0x3f );	// U+0080..U+00FF -> Latin-1
		} else if ( c >= 0x80 ) {
			while ( ( *s & 0xc0 ) == 0x80 ) {
				s++;	// other non-ASCII: dropped
			}
			continue;
		}
		Sys_QueEvent( 0, SE_CHAR, c, 0, 0, NULL );
	}
}

void IN_HandleEvents( void ) {
	SDL_Event	e;
	int			key;

	if ( !SDL_WasInit( SDL_INIT_VIDEO ) ) {
		return;
	}

	while ( SDL_PollEvent( &e ) ) {
		switch ( e.type ) {
		case SDL_KEYDOWN:
			key = IN_TranslateKey( &e.key.keysym );
#ifdef __APPLE__
			if ( ( e.key.keysym.mod & KMOD_GUI ) && e.key.keysym.sym == SDLK_q ) {
				Cbuf_ExecuteText( EXEC_APPEND, "quit\n" );
				break;
			}
#endif
			if ( key == K_ENTER && ( e.key.keysym.mod & ( KMOD_GUI | KMOD_ALT ) ) ) {
#ifdef __linux__
				if ( !( e.key.keysym.mod & KMOD_GUI ) ) {
					// Alt+Enter is handled by client/cl_keys.c on Linux
					Sys_QueEvent( 0, SE_KEY, key, qtrue, 0, NULL );
					break;
				}
#endif
				if ( !e.key.repeat ) {
					GLimp_ToggleFullscreen();
				}
				break;
			}
			if ( e.key.repeat && cls.keyCatchers == 0 ) {
				break;	// no auto repeat in the 3D game
			}
			if ( key ) {
				Sys_QueEvent( 0, SE_KEY, key, qtrue, 0, NULL );
			}
			skip_text = ( key == '`' );
			if ( key == K_BACKSPACE ) {
				Sys_QueEvent( 0, SE_CHAR, 'h' - 'a' + 1, 0, 0, NULL );
			} else if ( ( e.key.keysym.mod & KMOD_CTRL ) && e.key.keysym.sym >= SDLK_a && e.key.keysym.sym <= SDLK_z ) {
				Sys_QueEvent( 0, SE_CHAR, e.key.keysym.sym - SDLK_a + 1, 0, 0, NULL );
			}
			break;

		case SDL_KEYUP:
			key = IN_TranslateKey( &e.key.keysym );
			if ( key ) {
				Sys_QueEvent( 0, SE_KEY, key, qfalse, 0, NULL );
			}
			break;

		case SDL_TEXTINPUT:
			if ( skip_text ) {
				skip_text = qfalse;
				break;
			}
			IN_QueueText( e.text.text );
			break;

		case SDL_MOUSEMOTION:
			if ( mouse_active && ( e.motion.xrel || e.motion.yrel ) ) {
				Sys_QueEvent( 0, SE_MOUSE, e.motion.xrel, e.motion.yrel, 0, NULL );
			}
			break;

		case SDL_MOUSEBUTTONDOWN:
		case SDL_MOUSEBUTTONUP:
			switch ( e.button.button ) {
			case SDL_BUTTON_LEFT:	key = K_MOUSE1; break;
			case SDL_BUTTON_RIGHT:	key = K_MOUSE2; break;
			case SDL_BUTTON_MIDDLE:	key = K_MOUSE3; break;
			case SDL_BUTTON_X1:		key = K_MOUSE4; break;
			case SDL_BUTTON_X2:		key = K_MOUSE5; break;
			default:				key = 0; break;
			}
			if ( key ) {
				Sys_QueEvent( 0, SE_KEY, key, e.type == SDL_MOUSEBUTTONDOWN, 0, NULL );
			}
			break;

		case SDL_MOUSEWHEEL:
			if ( e.wheel.y ) {
				key = e.wheel.y > 0 ? K_MWHEELUP : K_MWHEELDOWN;
				Sys_QueEvent( 0, SE_KEY, key, qtrue, 0, NULL );
				Sys_QueEvent( 0, SE_KEY, key, qfalse, 0, NULL );
			}
			break;

		case SDL_WINDOWEVENT:
			if ( e.window.event == SDL_WINDOWEVENT_FOCUS_LOST ) {
				IN_DeactivateMouse();
				Key_ClearStates();
			}
			break;

		case SDL_QUIT:
			Cbuf_ExecuteText( EXEC_APPEND, "quit\n" );
			break;

		default:
			break;
		}
	}
}

void Sys_SendKeyEvents( void ) {
	IN_HandleEvents();
}

// joystick: not supported (as in the Linux build without linux_joystick.c)
void IN_StartupJoystick( void ) {
}

void IN_JoyMove( void ) {
}

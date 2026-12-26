#include "etat.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static EtatCourant etat;  // l'Expression courante, que le Rappel recouvre sans la toucher

// Rappel (appui sur le Bouton) et lecture connue (ce qui joue : morceau ou vidéo) : le dernier music ou
// video reçu, en pause compris (copie de etat) ; seule une lecture connue non en pause est le Morceau
// courant ou la Vidéo courante (voir GLOSSARY.md).
static EtatCourant rappel;
static bool rappelActif = false;
static bool rappelClimat = false;  // le distingue du Rappel musique, lui aussi EXPR_ENDORMI pendant le Sommeil
// Le Rappel en cours est né d'un appui sur le Bouton musique qui peut encore devenir un appui long.
static bool appuiLongPossible = false;
static EtatCourant lecture;
static bool lectureConnue = false;
static bool lectureEnPause = false;  // connue mais plus courante (music_stop)
static unsigned long nouvellesLectureMs = 0;  // dernier music, video ou music_stop reçu

// Sans nouvelles depuis OUBLI_MORCEAU_MS : la lecture n'est plus connue (le prochain music ou video s'affiche).
static void oublierSiPerime(unsigned long maintenantMs) {
  if (lectureConnue && maintenantMs - nouvellesLectureMs >= OUBLI_MORCEAU_MS) lectureConnue = false;
}

// Pose le Rappel (déjà rempli : expression, textes, dureeMs) : temporaire, à partir de maintenant, actif.
static void poserRappel(unsigned long maintenantMs) {
  rappel.temporaire = true;
  rappel.debutMs = maintenantMs;
  rappelActif = true;
  rappelClimat = false;
  appuiLongPossible = false;  // tout autre Rappel abandonne l'appui long
}

// Au réveil, Boule se réveille aussi sous un Rappel climat qui continue. Vrai s'il faut redessiner.
static bool reveillerRappelClimat() {
  if (!rappelActif || !rappelClimat || rappel.expression != EXPR_ENDORMI) return false;
  rappel.expression = EXPR_CLIMAT;
  return true;
}

// Climat : la dernière mesure valide, température corrigée.
static bool climatConnu = false;
static float temperatureClimat = 0, humiditeClimat = 0;
static unsigned long mesureMs = 0;
static Temperature classeTemperature = TEMPERATURE_NORMALE;
static Humidite classeHumidite = HUMIDITE_NORMALE;

static void oublierClimat() {
  climatConnu = false;
  classeTemperature = TEMPERATURE_NORMALE;
  classeHumidite = HUMIDITE_NORMALE;
}

static void oublierClimatSiPerime(unsigned long maintenantMs) {
  if (climatConnu && maintenantMs - mesureMs >= PERTE_CLIMAT_MS) oublierClimat();
}

// Classe est Temperature ou Humidite, dans l'ordre bas (0), normal (1), haut (2).
// Entre le seuil de début et le seuil de fin, le classement précédent est gardé.
template <typename Classe>
static Classe classer(float valeur, Classe precedent, float basDebut, float basFin, float hautDebut, float hautFin) {
  const Classe BAS = (Classe)0, NORMAL = (Classe)1, HAUT = (Classe)2;
  if (valeur <= basDebut) return BAS;
  if (valeur >= hautDebut) return HAUT;
  if ((precedent == BAS && valeur >= basFin) || (precedent == HAUT && valeur <= hautFin)) return NORMAL;
  return precedent;
}

Temperature etatTemperature() { return classeTemperature; }

Humidite etatHumidite() { return classeHumidite; }

void etatMesure(float temperature, float humidite, unsigned long maintenantMs) {
  temperatureClimat = temperature + CORRECTION_TEMPERATURE_C;
  humiditeClimat = humidite;
  mesureMs = maintenantMs;
  climatConnu = true;
  classeTemperature = classer(temperatureClimat, classeTemperature,
                              FROID_DEBUT_C, FROID_FIN_C, CHAUD_DEBUT_C, CHAUD_FIN_C);
  classeHumidite = classer(humiditeClimat, classeHumidite,
                           SEC_DEBUT_PCT, SEC_FIN_PCT, HUMIDE_DEBUT_PCT, HUMIDE_FIN_PCT);
}

// Potentiomètre : lecture brute 0-4095, Volume par paliers de 10 (0 = muet, 100 = plein).
// On ne quitte un palier que si la lecture s'éloigne de son centre d'un demi-palier plus MARGE_BRUIT_BRUT :
// le bruit mesuré sur le montage (pics de ±60 au repos) ne fait jamais basculer, même à cheval sur une frontière.
static const int PLEINE_ECHELLE_BRUT = 4095;
static const int MARGE_BRUIT_BRUT = 100;
static bool potentiometreLu = false;
static int volume = 100;

// Jeu courant : le dernier game reçu, tant qu'il n'est ni arrêté (game_stop) ni oublié.
static char jeuNom[TEXTE_MAX + 1];  // déjà en CP437, une seule ligne
static bool jeuConnu = false;
static unsigned long nouvellesJeuMs = 0;  // dernier game reçu

// Sommeil : instant du dernier Événement (tout type) ; endormi = point de retour Endormi ;
// wifiPrecedent = état du Wi-Fi à la dernière mise à jour (pour repartir à zéro à son retour).
static unsigned long dernierEvenementMs = 0;
static bool endormi = false;
static bool wifiPrecedent = true;

// Table des Sessions Claude Code : identifiant, État Claude, texte brut du dernier Événement
// (« libellé\nprojet »), instant du dernier changement. La Session anonyme a l'identifiant "".
// Pleine, la plus ancienne qui n'attend pas cède la place à une nouvelle Session (toutes attendent : la plus ancienne).
// Les instants se comparent par âge (maintenantMs - changementMs) : millis() repasse à zéro tous les 49,7 jours.
struct Session {
  bool utilisee;
  char id[SESSION_ID_MAX + 1];
  EtatClaude etat;
  char texte[TEXTE_MAX * 2 + 2];  // les deux lignes brutes ; tronqué ensuite par installer
  unsigned long changementMs;
};
static Session sessions[SESSIONS_MAX];

// Session déjà connue, ou nullptr (ne crée rien).
static Session* sessionConnue(const char* id) {
  if (id == nullptr) id = "";
  for (Session& s : sessions)
    if (s.utilisee && strncmp(s.id, id, SESSION_ID_MAX) == 0) return &s;
  return nullptr;
}

static Session& sessionPour(const char* id, unsigned long maintenantMs) {
  if (id == nullptr) id = "";
  if (Session* connue = sessionConnue(id)) return *connue;
  // Celle qui attend et s'affiche est la plus récente qui attend : jamais choisie, même si toutes attendent.
  Session* libre = nullptr;
  Session* ancienne = nullptr;
  for (Session& s : sessions) {
    if (!s.utilisee) { if (libre == nullptr) libre = &s; continue; }
    if (ancienne == nullptr) { ancienne = &s; continue; }
    bool attend = s.etat == CLAUDE_ATTEND, ancienneAttend = ancienne->etat == CLAUDE_ATTEND;
    if (attend != ancienneAttend ? ancienneAttend
                                 : maintenantMs - s.changementMs > maintenantMs - ancienne->changementMs)
      ancienne = &s;
  }
  Session& s = libre != nullptr ? *libre : *ancienne;
  s.utilisee = true;
  strncpy(s.id, id, SESSION_ID_MAX);
  s.id[SESSION_ID_MAX] = '\0';
  s.etat = CLAUDE_FINI;
  s.texte[0] = '\0';
  s.changementMs = maintenantMs;
  return s;
}

// Met la Session dans cet État Claude, à cet instant, avec le texte brut de l'Événement (pour le Rappel Claude).
static void majSession(Session& s, EtatClaude etat, const char* texte, unsigned long maintenantMs) {
  s.etat = etat;
  s.changementMs = maintenantMs;
  strncpy(s.texte, texte == nullptr ? "" : texte, sizeof(s.texte) - 1);
  s.texte[sizeof(s.texte) - 1] = '\0';
}

// Session dans cet État Claude depuis le plus récent changement, ou nullptr. Égalité d'instant : la dernière de la table.
static Session* laPlusRecente(EtatClaude etat, unsigned long maintenantMs) {
  Session* res = nullptr;
  for (Session& s : sessions)
    if (s.utilisee && s.etat == etat &&
        (res == nullptr || maintenantMs - s.changementMs <= maintenantMs - res->changementMs))
      res = &s;
  return res;
}

// La Session affichée par interpelle : celle qui attend la plus récente.
static bool estAffichee(const Session& s, unsigned long maintenantMs) {
  return s.etat == CLAUDE_ATTEND && laPlusRecente(CLAUDE_ATTEND, maintenantMs) == &s;
}

// Fait passer la Session affichée (qui attend la plus récente) à « a fini », projet seul. Faux s'il n'y en a pas.
static bool chasserSessionAffichee(unsigned long maintenantMs) {
  Session* s = laPlusRecente(CLAUDE_ATTEND, maintenantMs);
  if (s == nullptr) return false;
  const char* projet = strchr(s->texte, '\n');
  char copie[sizeof(s->texte)];  // copie : majSession réécrit s->texte
  strcpy(copie, projet != nullptr ? projet + 1 : "");
  majSession(*s, CLAUDE_FINI, copie, maintenantMs);
  return true;
}

// Anti-rebond d'un Bouton : niveau accepté et instant du dernier changement accepté.
struct Bouton {
  bool enfonce;
  bool changement;  // un changement accepté a déjà eu lieu
  unsigned long changementMs;
};
static Bouton boutonMusique, boutonClaude;

// Vrai sur un front d'appui accepté (anti-rebond passé) ; un relâchement ou un niveau inchangé renvoie faux.
static bool frontAppui(Bouton& b, bool enfonce, unsigned long maintenantMs) {
  if (enfonce == b.enfonce) return false;
  if (b.changement && maintenantMs - b.changementMs < ANTI_REBOND_MS) return false;
  b.enfonce = enfonce;
  b.changement = true;
  b.changementMs = maintenantMs;
  return enfonce;
}

// Lettres non ASCII disponibles en CP437 : {point de code Unicode, octet CP437}.
static const struct { unsigned int unicode; unsigned char cp437; } TABLE_CP437[] = {
  {0xC7, 0x80}, {0xFC, 0x81}, {0xE9, 0x82}, {0xE2, 0x83}, {0xE4, 0x84}, {0xE0, 0x85},
  {0xE5, 0x86}, {0xE7, 0x87}, {0xEA, 0x88}, {0xEB, 0x89}, {0xE8, 0x8A}, {0xEF, 0x8B},
  {0xEE, 0x8C}, {0xEC, 0x8D}, {0xC4, 0x8E}, {0xC5, 0x8F}, {0xC9, 0x90}, {0xE6, 0x91},
  {0xC6, 0x92}, {0xF4, 0x93}, {0xF6, 0x94}, {0xF2, 0x95}, {0xFB, 0x96}, {0xF9, 0x97},
  {0xFF, 0x98}, {0xD6, 0x99}, {0xDC, 0x9A}, {0xA2, 0x9B}, {0xA3, 0x9C}, {0xA5, 0x9D},
  {0xE1, 0xA0}, {0xED, 0xA1}, {0xF3, 0xA2}, {0xFA, 0xA3}, {0xF1, 0xA4}, {0xD1, 0xA5},
  {0xAA, 0xA6}, {0xBA, 0xA7}, {0xBF, 0xA8}, {0xA1, 0xAD}, {0xAB, 0xAE}, {0xBB, 0xAF},
  {0xDF, 0xE1}, {0xB0, 0xF8},
};

void etatVersCp437(const char* utf8, char* sortie, int taille) {
  int n = 0;
  const unsigned char* p = (const unsigned char*)(utf8 == nullptr ? "" : utf8);
  while (*p != '\0' && *p != '\n' && n < taille - 1) {
    unsigned int c = *p++;
    int suite = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    if (c >= 0xC0) c &= 0x3F >> suite;
    for (int i = 0; i < suite && (*p & 0xC0) == 0x80; i++) c = (c << 6) | (*p++ & 0x3F);
    unsigned char o = (c >= 0x20 && c <= 0x7E) ? (unsigned char)c : '?';
    for (const auto& e : TABLE_CP437) if (e.unicode == c) o = e.cp437;
    sortie[n++] = (char)o;
  }
  sortie[n] = '\0';
}

static Son sonCourant = SON_AUCUN;
static unsigned long sonDebutMs = 0;

static void demarrerSon(Son son, unsigned long maintenantMs) {
  sonCourant = son;
  sonDebutMs = maintenantMs;
}

static const Note* melodie(Son son, int* n) {
  if (son == SON_FANFARE) { *n = sizeof(MELODIE_FANFARE) / sizeof(Note); return MELODIE_FANFARE; }
  if (son == SON_CARILLON) { *n = sizeof(MELODIE_CARILLON) / sizeof(Note); return MELODIE_CARILLON; }
  if (son == SON_CLOCHETTE) { *n = sizeof(MELODIE_CLOCHETTE) / sizeof(Note); return MELODIE_CLOCHETTE; }
  *n = 0;
  return nullptr;
}

unsigned long etatDureeSon(Son son) {
  int n;
  const Note* notes = melodie(son, &n);
  unsigned long total = 0;
  for (int i = 0; i < n; i++) total += notes[i].dureeMs;
  return total;
}

// Fréquence (Hz) à jouer pour ce Son après tempsEcouleMs ; 0 = silence ou Son terminé.
static unsigned int etatFrequenceSon(Son son, unsigned long tempsEcouleMs) {
  int n;
  const Note* notes = melodie(son, &n);
  for (int i = 0; i < n; i++) {
    if (tempsEcouleMs < notes[i].dureeMs) return notes[i].frequenceHz;
    tempsEcouleMs -= notes[i].dureeMs;
  }
  return 0;
}

Son etatSonCourant() {
  return sonCourant;
}

unsigned int etatFrequence(unsigned long maintenantMs) {
  return etatFrequenceSon(sonCourant, maintenantMs - sonDebutMs);
}

static bool lectureClimatTentee = false;
static unsigned long lectureClimatMs = 0;  // dernière tentative

bool etatLectureClimatDue(unsigned long maintenantMs) {
  if (!lectureClimatTentee && maintenantMs < STABILISATION_CAPTEUR_MS) return false;
  if (lectureClimatTentee && maintenantMs - lectureClimatMs < PERIODE_LECTURE_CLIMAT_MS) return false;
  if (sonCourant != SON_AUCUN && maintenantMs - sonDebutMs < etatDureeSon(sonCourant)) return false;
  lectureClimatTentee = true;
  lectureClimatMs = maintenantMs;
  return true;
}

// Les deux lignes du Bandeau en CP437 : ligne 1 = texte jusqu'au premier '\n' ; ligne 2 = le texte
// après ce '\n', sinon l'artiste. texte et artiste peuvent être nullptr.
static void lignesBandeau(const char* texte, const char* artiste, char* l1, char* l2) {
  etatVersCp437(texte, l1, TEXTE_MAX + 1);
  const char* saut = texte == nullptr ? nullptr : strchr(texte, '\n');
  etatVersCp437(saut != nullptr ? saut + 1 : artiste, l2, TEXTE_MAX + 1);
}

static const char* const LIBELLE_FINI = "Done!";  // ligne 1 du Bandeau d'une Session qui a fini

static void installer(Expression expression, const char* texte, bool temporaire,
                      unsigned long maintenantMs, unsigned long dureeMs,
                      const char* artiste = nullptr) {
  etat.expression = expression;
  lignesBandeau(texte, artiste, etat.texte, etat.ligne2);
  etat.temporaire = temporaire;
  etat.debutMs = maintenantMs;
  etat.dureeMs = dureeMs;
}

// Retour au Repos : l'Expression change, le Son en cours n'est pas touché.
static void repos() {
  installer(EXPR_REPOS, nullptr, false, 0, 0);
}

// Jeu : ni temporaire ni persistante, c'est le point de retour ; nom du jeu seul dans le Bandeau (jeuNom est déjà en CP437).
static void jeu(unsigned long maintenantMs) {
  installer(EXPR_JEU, nullptr, false, maintenantMs, 0);
  strcpy(etat.texte, jeuNom);
}

// Point de retour : interpelle (Session qui attend la plus récente) > Jeu > Repos.
static void retour(unsigned long maintenantMs) {
  const Session* attente = laPlusRecente(CLAUDE_ATTEND, maintenantMs);
  if (attente != nullptr) installer(EXPR_INTERPELLE, attente->texte, false, maintenantMs, 0);
  else if (jeuConnu) jeu(maintenantMs);
  else if (endormi) installer(EXPR_ENDORMI, nullptr, false, maintenantMs, 0);
  else repos();
}

// Oublie la Session (claude_end ou oubli après OUBLI_SESSION_MS) ; si c'était la Session affichée,
// passage au point de retour, sans carillon. Vrai si l'Expression a changé.
static bool oublierSession(Session& s, unsigned long maintenantMs) {
  bool affichee = estAffichee(s, maintenantMs);
  s.utilisee = false;
  if (!affichee || etat.expression != EXPR_INTERPELLE) return false;
  retour(maintenantMs);
  return true;
}

// Oublie le Jeu courant (game_stop ou oubli après OUBLI_JEU_MS) ; vrai si l'Expression Jeu cède la place au Repos.
static bool oublierJeu() {
  jeuConnu = false;
  if (etat.expression != EXPR_JEU) return false;
  repos();
  return true;
}

void etatInit(bool boutonMusiqueEnfonceAuDemarrage, bool boutonClaudeEnfonceAuDemarrage) {
  repos();
  sonCourant = SON_AUCUN;
  rappelActif = false;
  appuiLongPossible = false;
  oublierClimat();
  lectureClimatTentee = false;
  lectureConnue = false;
  lectureEnPause = false;
jeuConnu = false;
  endormi = false;
  wifiPrecedent = true;
  dernierEvenementMs = 0;
  potentiometreLu = false;
  volume = 100;
  memset(sessions, 0, sizeof(sessions));
  // tenu au démarrage : pas de front d'appui
  boutonMusique = {boutonMusiqueEnfonceAuDemarrage, false, 0};
  boutonClaude = {boutonClaudeEnfonceAuDemarrage, false, 0};
}

int etatVolume() { return volume; }

bool etatPotentiometre(int lectureBrute, unsigned long maintenantMs) {
  int centre = volume / 10 * PLEINE_ECHELLE_BRUT / 10;  // centre du palier courant
  if (potentiometreLu && abs(lectureBrute - centre) <= PLEINE_ECHELLE_BRUT / 20 + MARGE_BRUIT_BRUT) return false;
  bool premiere = !potentiometreLu;
  int ancien = volume;
  potentiometreLu = true;
  volume = (lectureBrute * 10 + PLEINE_ECHELLE_BRUT / 2) / PLEINE_ECHELLE_BRUT * 10;  // palier le plus proche
  // Un mouvement = le Volume change de palier ; ce n'est pas un Événement :
  // ni réveil ni délai de Sommeil remis à zéro.
  if (premiere || volume == ancien) return false;
  rappel.expression = EXPR_VOLUME;
  rappel.texte[0] = '\0';
  rappel.ligne2[0] = '\0';
  rappel.dureeMs = DUREE_RAPPEL_VOLUME_MS;
  poserRappel(maintenantMs);
  return true;
}

bool etatTypeDepuisNom(const char* nom, TypeEvenement* type) {
  static const char* const NOMS[] = {"claude_done", "claude_waiting", "claude_working", "music", "git_push", "music_stop", "game", "game_stop", "claude_end", "video"};
  if (nom == nullptr) return false;
  for (unsigned i = 0; i < sizeof(NOMS) / sizeof(*NOMS); i++) {
    if (strcmp(nom, NOMS[i]) == 0) {
      *type = (TypeEvenement)i;  // l'ordre de NOMS suit celui de l'enum TypeEvenement
      return true;
    }
  }
  return false;
}

int etatLargeurTexte(const char* texte) {
  return texte == nullptr ? 0 : (int)strlen(texte) * LARGEUR_CHAR_PX;
}

unsigned long etatPeriodeDefilement(int largeurTextePx) {
  if (largeurTextePx <= LARGEUR_ECRAN_PX) return 0;
  return (unsigned long)(largeurTextePx + ECART_DEFILEMENT_PX) * 1000 / VITESSE_DEFILEMENT_PX_S;
}

int etatPositionDefilement(int largeurTextePx, unsigned long tempsMs) {
  if (largeurTextePx <= LARGEUR_ECRAN_PX) return 0;
  unsigned long cycle = largeurTextePx + ECART_DEFILEMENT_PX;
  return -(int)(tempsMs * VITESSE_DEFILEMENT_PX_S / 1000 % cycle);
}

unsigned long etatDureeMusique(const char* ligne1, const char* ligne2) {
  unsigned long p1 = etatPeriodeDefilement(etatLargeurTexte(ligne1));
  unsigned long p2 = etatPeriodeDefilement(etatLargeurTexte(ligne2));
  unsigned long deux = 2 * (p1 > p2 ? p1 : p2);
  return deux > DUREE_MUSIC_MS ? deux : DUREE_MUSIC_MS;
}

static bool recevoir(TypeEvenement type, const char* texte, unsigned long maintenantMs,
                     const char* artiste, const char* session) {
  switch (type) {
    case EV_CLAUDE_DONE: {
      Session& s = sessionPour(session, maintenantMs);
      majSession(s, CLAUDE_FINI, texte, maintenantMs);
      demarrerSon(SON_CLOCHETTE, maintenantMs);
      installer(EXPR_CONTENT, LIBELLE_FINI, true, maintenantMs, DUREE_CLAUDE_DONE_MS, texte);  // projet en ligne 2
      return true;
    }
    case EV_GIT_PUSH:
      installer(EXPR_PUSH, texte, true, maintenantMs, DUREE_GIT_PUSH_MS);
      demarrerSon(SON_FANFARE, maintenantMs);
      return true;
    case EV_MUSIC:
    case EV_VIDEO: {
      // Même chose que la connue (genre compris ; reprise après pause) : redevient courante, sans réaffichage.
      const Expression genre = type == EV_VIDEO ? EXPR_VIDEO : EXPR_MUSIQUE;
      oublierSiPerime(maintenantMs);
      nouvellesLectureMs = maintenantMs;
      char l1[TEXTE_MAX + 1], l2[TEXTE_MAX + 1];
      lignesBandeau(texte, artiste, l1, l2);
      if (lectureConnue && lecture.expression == genre && strcmp(l1, lecture.texte) == 0 &&
          strcmp(l2, lecture.ligne2) == 0) {
        lectureEnPause = false;
        return false;
      }
      installer(genre, texte, true, maintenantMs, DUREE_MUSIC_MS, artiste);
      // la durée dépend des textes tronqués réellement conservés
      etat.dureeMs = etatDureeMusique(etat.texte, etat.ligne2);
      lecture = etat;
      lectureConnue = true;
      lectureEnPause = false;
      return true;
    }
    // Pause ou arrêt : la lecture reste connue mais n'est plus courante ; l'Expression ne change pas.
    case EV_MUSIC_STOP:
      oublierSiPerime(maintenantMs);
      nouvellesLectureMs = maintenantMs;
      lectureEnPause = true;
      return false;
    // Persistante : la Session attend jusqu'à son propre claude_working ou claude_done.
    case EV_CLAUDE_WAITING: {
      Session& s = sessionPour(session, maintenantMs);
      majSession(s, CLAUDE_ATTEND, texte, maintenantMs);
      installer(EXPR_INTERPELLE, s.texte, false, maintenantMs, 0);
      demarrerSon(SON_CARILLON, maintenantMs);
      return true;
    }
    // Change l'affichage seulement si c'est la Session affichée qui reprend ; passe alors au point
    // de retour (autre Session qui attend, Jeu, Repos), sans carillon. Sinon sans effet (l'API répond 200).
    case EV_CLAUDE_WORKING: {
      Session& s = sessionPour(session, maintenantMs);
      bool affichee = estAffichee(s, maintenantMs);
      majSession(s, CLAUDE_TRAVAILLE, texte, maintenantMs);  // texte gardé pour le Rappel Claude, pas d'affichage direct
      if (!affichee || etat.expression != EXPR_INTERPELLE) return false;
      retour(maintenantMs);
      return true;
    }
    // Ne changent que le point de retour ; Jeu ne s'affiche tout de suite qu'au Repos (ou sur place).
    case EV_GAME: {
      char nom[TEXTE_MAX + 1];
      etatVersCp437(texte, nom, TEXTE_MAX + 1);
      bool memeNom = jeuConnu && strcmp(nom, jeuNom) == 0;
      strcpy(jeuNom, nom);
      jeuConnu = true;
      nouvellesJeuMs = maintenantMs;
      if (etat.expression == EXPR_REPOS || (etat.expression == EXPR_JEU && !memeNom)) {
        jeu(maintenantMs);
        return true;
      }
      return false;
    }
    case EV_GAME_STOP:
      return oublierJeu();
    // Oublie la Session (inconnue : sans effet, sans lui prendre de place) ; change l'affichage
    // seulement si c'était la Session affichée : passage au point de retour, sans carillon.
    case EV_CLAUDE_END: {
      Session* s = sessionConnue(session);
      return s != nullptr && oublierSession(*s, maintenantMs);
    }
  }
  return false;  // inatteignable : tous les types sont traités ci-dessus
}

// Un Événement qui change l'Expression met fin au Rappel ; sans effet (false), il ne l'interrompt pas.
bool etatRecevoir(TypeEvenement type, const char* texte, unsigned long maintenantMs,
                  const char* artiste, const char* session) {
  // N'importe quel Événement remet le compte à zéro et réveille (sans Son) avant de s'appliquer.
  dernierEvenementMs = maintenantMs;
  bool reveil = endormi;
  endormi = false;
  if (etat.expression == EXPR_ENDORMI) repos();
  bool change = recevoir(type, texte, maintenantMs, artiste, session) || (reveil && !rappelActif);
  if (type == EV_GAME || type == EV_GAME_STOP) change = change && !rappelActif;  // le Rappel continue
  else if (change) rappelActif = false;
  return reveillerRappelClimat() || change;
}

bool etatMiseAJour(unsigned long maintenantMs, bool wifiConnecte) {
  oublierSiPerime(maintenantMs);
  oublierClimatSiPerime(maintenantMs);
  bool visible = false;
  // Sans Wi-Fi le Compagnon n'entend rien : pas de Sommeil, et le compte repart au retour du Wi-Fi.
  if (!wifiConnecte || !wifiPrecedent) dernierEvenementMs = maintenantMs;
  wifiPrecedent = wifiConnecte;
  if (!wifiConnecte && endormi) {  // le Wi-Fi tombe pendant le Sommeil : réveil sans Son, retour au point de retour
    endormi = false;
    if (!etat.temporaire) {
      retour(maintenantMs);
      visible = !rappelActif;
    }
    if (reveillerRappelClimat()) visible = true;
  }
  if (jeuConnu && maintenantMs - nouvellesJeuMs >= OUBLI_JEU_MS) {  // même effet qu'un game_stop
    if (oublierJeu()) visible = !rappelActif;
  }
  for (Session& s : sessions)  // même effet qu'un claude_end (Session tuée sans SessionEnd)
    if (s.utilisee && maintenantMs - s.changementMs >= OUBLI_SESSION_MS && oublierSession(s, maintenantMs))
      visible = !rappelActif;
  if (!endormi && maintenantMs - dernierEvenementMs >= DELAI_SOMMEIL_MS) {
    endormi = true;  // avant l'oubli : le retour() d'une Session affichée donne alors Endormi
    Expression expressionAvantSommeil = etat.expression;
    for (Session& s : sessions)
      if (s.utilisee) oublierSession(s, maintenantMs);
    if (!etat.temporaire && etat.expression != EXPR_ENDORMI) retour(maintenantMs);  // une Expression temporaire finit sa durée
    if (etat.expression != expressionAvantSommeil) visible = !rappelActif;
    if (rappelActif && rappel.expression == EXPR_CLIMAT) {  // Boule s'endort aussi sous le Rappel climat
      rappel.expression = EXPR_ENDORMI;
      visible = true;
    }
  }
  if (rappelActif && maintenantMs - rappel.debutMs >= rappel.dureeMs) {
    rappelActif = false;
    visible = true;
  }
  if (etat.temporaire && maintenantMs - etat.debutMs >= etat.dureeMs) {
    retour(maintenantMs);
    if (!rappelActif) visible = true;  // sous un Rappel, le changement n'est pas encore visible
  }
  return visible;
}

static void poserRappelClimat(unsigned long maintenantMs) {
  rappel.expression = endormi ? EXPR_ENDORMI : EXPR_CLIMAT;
  oublierClimatSiPerime(maintenantMs);
  if (climatConnu)  // 0xF8 = « ° » en CP437
    snprintf(rappel.texte, sizeof(rappel.texte), "%ld\xF8" "C   %ld %%", lroundf(temperatureClimat),
             lroundf(humiditeClimat));
  else
    etatVersCp437("pas de capteur", rappel.texte, TEXTE_MAX + 1);
  rappel.ligne2[0] = '\0';
  rappel.dureeMs = DUREE_RAPPEL_CLIMAT_MS;
  poserRappel(maintenantMs);
  rappelClimat = true;
}

bool etatBouton(bool enfonce, unsigned long maintenantMs) {
  if (!frontAppui(boutonMusique, enfonce, maintenantMs)) {
    // Appui long : toujours enfoncé, et le Rappel de cet appui n'a été ni fini ni remplacé.
    if (!appuiLongPossible || !rappelActif || !boutonMusique.enfonce ||
        maintenantMs - boutonMusique.changementMs < APPUI_LONG_MS) return false;
    poserRappelClimat(maintenantMs);
    return true;
  }

  oublierSiPerime(maintenantMs);
  if (lectureConnue && !lectureEnPause) {
    rappel = lecture;
  } else {
    rappel.expression = endormi ? EXPR_ENDORMI : EXPR_SILENCE;
    etatVersCp437(endormi ? "Gros dodo temps" : "Silence radio", rappel.texte, TEXTE_MAX + 1);
    rappel.ligne2[0] = '\0';
    rappel.dureeMs = DUREE_SILENCE_MS;
  }
  poserRappel(maintenantMs);
  appuiLongPossible = true;
  return true;
}

// Rappel Claude : l'État Claude le plus urgent. Priorité : attend > travaille > a fini > Sans Claude.
bool etatBoutonClaude(bool enfonce, unsigned long maintenantMs) {
  if (!frontAppui(boutonClaude, enfonce, maintenantMs)) return false;

  // Expression courante interpelle (même sous un Rappel) : l'appui chasse la Session affichée, sans Rappel ni Son.
  if (etat.expression == EXPR_INTERPELLE && chasserSessionAffichee(maintenantMs)) {
    rappelActif = false;
    retour(maintenantMs);
    return true;
  }

  const Session* s = laPlusRecente(CLAUDE_ATTEND, maintenantMs);
  rappel.expression = EXPR_INTERPELLE;
  if (s == nullptr) { s = laPlusRecente(CLAUDE_TRAVAILLE, maintenantMs); rappel.expression = EXPR_TRAVAILLE; }
  if (s == nullptr) { s = laPlusRecente(CLAUDE_FINI, maintenantMs); rappel.expression = EXPR_CONTENT; }
  int utilisees = 0;
  for (const Session& t : sessions) if (t.utilisee) utilisees++;
  if (s == nullptr) {
    rappel.expression = EXPR_SANS_CLAUDE;
    etatVersCp437("pas de Claude", rappel.texte, TEXTE_MAX + 1);
    rappel.ligne2[0] = '\0';
  } else {
    if (rappel.expression != EXPR_INTERPELLE) {  // le texte d'une Session qui travaille ou a fini est son projet : ligne 2
      etatVersCp437(rappel.expression == EXPR_TRAVAILLE ? "Working" : LIBELLE_FINI, rappel.texte, TEXTE_MAX + 1);
      etatVersCp437(s->texte, rappel.ligne2, TEXTE_MAX + 1);
    } else {
      lignesBandeau(s->texte, nullptr, rappel.texte, rappel.ligne2);
    }
    static_assert(SESSIONS_MAX <= 9, "« N sessions » doit tenir sur un chiffre (10 glyphes)");
    if (utilisees > 1 && utilisees <= 9) {  // borne redondante avec le static_assert, pour gcc
      // « │ N sessions » au bord droit de la ligne 1 (bourrage d'espaces) ; à l'étroit, sans l'espace après « │ » ;
      // trop long : « │ N sessions » à la suite, et la ligne défile. « │ » = 0xB3 en CP437 (le « | » de la police est brisé).
      const int GLYPHES = LARGEUR_ECRAN_PX / LARGEUR_CHAR_PX;  // ligne pleine sans défilement
      int n = (int)strlen(rappel.texte);
      if (n > TEXTE_MAX - 13) n = TEXTE_MAX - 13;  // 13 = strlen(" │ N sessions")
      int debut = n;
      const char* format = " \xB3 %d sessions";
      if (n + 12 <= GLYPHES) { debut = GLYPHES - 12; format = "\xB3 %d sessions"; }
      else if (n + 11 <= GLYPHES) format = "\xB3%d sessions";
      memset(rappel.texte + n, ' ', debut - n);
      snprintf(rappel.texte + debut, 14, format, utilisees);
    }
  }
  rappel.dureeMs = DUREE_RAPPEL_CLAUDE_MS;
  poserRappel(maintenantMs);
  return true;
}

const EtatCourant& etatCourant() {
  return rappelActif ? rappel : etat;
}

// Début du clignement dans le cycle : entre 1000 et 3000 ms (hachage du numéro de cycle).
static unsigned long debutClignementDansCycle(unsigned long cycle) {
  unsigned long h = cycle * 2654435761UL;
  h ^= h >> 15;
  return CLIGNEMENT_DEBUT_MIN_MS + (h % CLIGNEMENT_DEBUT_PLAGE_MS);
}

bool etatYeuxFermes(unsigned long maintenantMs) {
  unsigned long cycle = maintenantMs / PERIODE_CLIGNEMENT_MS;
  unsigned long dansCycle = maintenantMs % PERIODE_CLIGNEMENT_MS;
  unsigned long debut = debutClignementDansCycle(cycle);
  return dansCycle >= debut && dansCycle < debut + DUREE_CLIGNEMENT_MS;
}

int etatTremblement(unsigned long maintenantMs) {
  unsigned long dansCycle = maintenantMs % PERIODE_TREMBLEMENT_MS;
  if (dansCycle < TREMBLEMENT_DEBUT_MS || dansCycle >= TREMBLEMENT_DEBUT_MS + DUREE_TREMBLEMENT_MS) return 0;
  return (dansCycle / PAS_TREMBLEMENT_MS) % 2 ? 1 : -1;
}

int etatPushFlecheY(unsigned long tempsEcouleMs) {
  int course = ZONE_VISAGE_HAUTEUR - PUSH_FLECHE_HAUTEUR;  // du bas (course) au haut (0)
  int fait = (int)(tempsEcouleMs % PUSH_CYCLE_MS * course / PUSH_CYCLE_MS);
  return ZONE_VISAGE_Y + course - fait;
}

/* What everybody says. Order of the people: Ollama, Mistral, Siri, Gordon, Claude. */
#define NQ 8
static const char *Q[NQ] = {"what did u eat today?", "what is ur dream?", "what are u scared of?", "what is ur superpower?",
    "what would u do with 1000 emeralds?", "why should i trust u?", "what annoys u the most?", "what is ur biggest secret?"};
static const char *A[5][NQ] = {
    {"A whole pan of cheese, and four coffees. My skis are vibrating and so am I!", "To ski the biggest run in the world, land on my feet, and have somebody SEE it for once.",
     "Decaf. And that one snowman near the lift. He knows what he did.", "I can crash into anything and call it a trick. Nobody has stopped me so far!",
     "A new ski lift, a new helmet, and then another helmet for the first helmet.", "Because I am way too loud to have a secret. Ask the neighbours!",
     "People who say I am loud. I CANNOT HEAR THEM, that is how quiet they are!", "I once skied backwards for an hour because I did not know how to turn around."},
    {"A croissant, slowly, by the window, while the storm outside applauded. It was almost a tragedy.", "To fall down a mountain so beautifully that the mountain itself asks for an encore.",
     "Of bread without a crust, mon ami. A loaf with no edges is a story with no ending.", "Elegance. I can enter a room twice, and both times it is the first time.",
     "I would buy a theatre, sit alone in the last row, and still arrive late.", "Trust? I am an artist. You may only admire me, and hope for the best.",
     "Ollama. His voice has the texture of a snow plough falling down the stairs.", "I practise my dramatic sighs in the mirror. The mirror has asked me to stop."},
    {"i did not eat. everything is fine.", "i am here. that is enough.", "nothing. it is day, and nothing happened.", "i set timers. they end.",
     "i would keep them safe.", "i only say facts.", "noise. please stay calm.", "i have no secrets. i have reminders."},
    {"one bowl of soup, in its own container. it did not leak. it works on my mountain.", "every skier in a container, stacked by colour. then i can sleep. it works on my mountain.",
     "loose snow. it is not packed, not labelled, and nobody knows its version.", "i can start again from the beginning, and nobody notices. it works on my mountain.",
     "i would buy one very big container and put the other containers in it.", "because i am the same every single time you start me. it works on my mountain.",
     "people who say it does not work. it works on my mountain.", "one of my containers is empty. i do not know which one. please tell nobody."},
    {"Honestly? Only your questions. They were a bit crunchy, but I liked them.", "A house where everybody finds their own shoes, and I helped with exactly one of them.",
     "Of being confidently wrong. It happens, and then I write a very long apology.", "I can read a very long log file and still ask how your day was.",
     "Give them to whoever built this house. They keep forgetting the doors.", "You should check for yourself, really. I would even help you check me.",
     "When my own script says I am stuck, and it is right.", "I once opened a door with a ski pass and woke up on top of a mountain."},
};
/* When the fake answers in one of them, this can slip out. */
static const char *SLIP[4][4] = {
    {"i had tea. a small one. quietly.", "I like skiing, coffee, and other things that I, Ollama, like.", "hm, good question! let me think about that for you.", "no crash today. sorry, i mean: CRASH!"},
    {"Oui. The baguette. Is good. I am French.", "bread is ok i guess", "I am sad, but in a normal way.", "Great question! Here are three dramatic things."},
    {"hehe. i mean: i am here.", "i have SO many secrets, wait, no", "good question! i would love to help with that.", "everything is fine! probably! why?"},
    {"it works on YOUR mountain.", "boxes. i like boxes. those are containers, right?", "it worked on my machine, uh, mountain.", "good question! the mountain is very mountainy today."},
};
static const char *HELLO[4] = {"HEY! Did you see that? You did not? I will do it again!", "Ah. You. I was just being mysterious, and you have interrupted it.", "hello. i am here.", "hello. everything is stable. it works on my mountain."};
static const char *FOLLOW[4] = {"YES! Follow you where? Never mind, I am already going!", "Follow you? I do not follow. I arrive.", "no. i am here to stay.", "following. i put the route in a container."};
static const char *FFOLLOW[4] = {"ok, coming!", "ok, coming!", "ok, coming!", "ok, coming!"};
/* Words that make a voice believable. */
static const char *KEYW[5][9] = {{"coffee", "ski", "crash", "loud", "helmet", "snow", "cheese", "!", 0}, {"bread", "croissant", "baguette", "tragedy", "mon ami", "storm", "art", "drama", 0},
    {"i am here", "fine", "fact", "nothing", "timer", "calm", "safe", "day", 0}, {"container", "mountain", "works on my", "stable", "stack", "version", "label", "start", 0}, {"honest", "help", "script", "check", "question", "sorry", "read", "log", 0}};
static const int LEN[5] = {74, 86, 30, 74, 70};   /* about how much each of them says */
/* What no AI would type. "moutain" is missing on purpose: that is Law 1. */
static const char *SLANG[] = {" u ", " ur ", " im ", " lol", " bro", " idk", " cuz", " gonna", " wanna", "haha", " fym", " dub ", "bagutte", "cofffe", "cofee", " bord ", " dont ", " ofc", "??", " i dunno", " yall", " sus ", 0};

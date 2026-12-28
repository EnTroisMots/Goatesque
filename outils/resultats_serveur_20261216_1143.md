# Essais du serveur PyroSentinel

- Date : 16/12/2026 11:43
- Serveur : `http://127.0.0.1:8000` (version 1.3.0)
- Unités de test : `PU-T17797`, `PU-T17797B`, `PU-T17797K`, `PU-T17797S`
- Bilan : **45 / 46 conformes**

| Famille | Cas | Attendu | Obtenu | Verdict | Remarque |
|---|---|---|---|---|---|
| Santé | GET /api/health | status ok | 200 ok | **OK** | version 1.3.0 |
| Format | trame complète correcte | 201 success | 201 success / VERT | **OK** |  |
| Format | champ obligatoire absent : unit_id | 422 | 422 rejected | **OK** |  |
| Format | champ obligatoire absent : seq | 422 | 422 rejected | **OK** |  |
| Format | champ obligatoire absent : mode | 422 | 422 rejected | **OK** |  |
| Format | mode invalide (ROBOT) | 422 | 422 mode invalide 'ROBOT' (attendu: BALISE ou SONDE) | **OK** |  |
| Format | mode en minuscules (sonde) | 201, normalisé SONDE | 201 success / VERT | **OK** |  |
| Format | seq négatif | 422 | 422 seq hors bornes (-1) | **OK** |  |
| Format | seq > 2^32-1 | 422 | 422 seq hors bornes (4294967296) | **OK** |  |
| Format | type faux (t_air = texte) | 422 | 422 rejected | **OK** |  |
| Format | JSON cassé | 422 | 422 rejected | **OK** |  |
| Format | champ inconnu en plus | 201 (ignoré) | 201 success / VERT | **OK** | toléré : utile si la trame évolue |
| Null / err | err = 6, champs à null | 201, null conservés | 201 success / VERT | **OK** |  |
| Null / err | trame réelle de la carte (err = 29) | 201 | 201 success / VERT | **OK** |  |
| Null / err | sondes de sol en panne (t_sol = null) | pas VERT (état inconnu) | 201 success / VERT | **ÉCART** | si VERT : un capteur en panne est affiché « pas de danger » |
| Doublon | même (unit_id, seq) renvoyé | ignoré | 201 duplicate_ignored / VERT | **OK** | répondu en 201 : la carte ne le voit qu'au champ status |
| Doublon | même seq, autre unité | 201 success | 201 success / VERT | **OK** |  |
| Seuils | t_air = 39.9 | VERT | 201 success / VERT | **OK** |  |
| Seuils | t_air = 40.0 | JAUNE | 201 success / JAUNE | **OK** |  |
| Seuils | t_air = 55.0 | ROUGE | 201 success / ROUGE | **OK** |  |
| Seuils | t_sol = 49.9 | VERT | 201 success / VERT | **OK** |  |
| Seuils | t_sol = 50.0 | JAUNE | 201 success / JAUNE | **OK** |  |
| Seuils | t_sol = 70.0 | ROUGE | 201 success / ROUGE | **OK** |  |
| Seuils | t_sol_prof = 74.9 | VERT | 201 success / VERT | **OK** |  |
| Seuils | t_sol_prof = 75.0 | JAUNE | 201 success / JAUNE | **OK** |  |
| Seuils | t_sol_prof = 120.0 | ROUGE | 201 success / ROUGE | **OK** |  |
| Seuils | co_raw = 799 | VERT | 201 success / VERT | **OK** |  |
| Seuils | co_raw = 800 | JAUNE | 201 success / JAUNE | **OK** |  |
| Seuils | co_raw = 1500 | ROUGE | 201 success / ROUGE | **OK** |  |
| Clé | unité sans clé enregistrée, sans en-tête | 201 | 201 success / VERT | **OK** |  |
| Clé | POST /api/units/boot avec X-Unit-Key | 200 registered | 200 registered | **OK** |  |
| Clé | après boot : trame sans clé | 401 | 401 X-Unit-Key manquant ou invalide | **OK** |  |
| Clé | après boot : mauvaise clé | 401 | 401 X-Unit-Key manquant ou invalide | **OK** |  |
| Clé | après boot : bonne clé | 201 | 201 success / VERT | **OK** |  |
| Position | BALISE sans lat/lon | position reprise de l'unité | 201 success / VERT | **OK** | lat=43.1206 lon=5.9393 |
| Position | SONDE sans lat/lon (unité inconnue) | 201, position null | 201 success / VERT | **OK** |  |
| Position | POST /api/units/{id}/location | 200 updated | 200 updated | **OK** |  |
| Position | POST /api/units/associate (QR mobile) | 200 associated | 200 associated | **OK** |  |
| Retard | retard = 10 s (< seuil 30) | 201, retard ignoré | 201 success / VERT | **OK** |  |
| Retard | retard = 120 s | 201, heure de mesure = réception - 120 s | 201 success / VERT | **OK** |  |
| Retard | retard négatif | 422 | 422 retard négatif invalide (-5) | **OK** |  |
| Lecture | GET /api/measures/rejected | les refus de ce test y figurent | 200 | **OK** | 9 refus journalisés pour PU-T17797 |
| Lecture | GET /api/measures/latest | 200 | 200 | **OK** |  |
| Lecture | GET /api/units/PU-T17797/history | 200 | 200 | **OK** |  |
| Lecture | GET /api/measures/history?limit=5 | 200 | 200 | **OK** |  |
| Lecture | historique d'une unité inconnue | 404 | 404 | **OK** |  |

#include "services/EmailFilter.h"
#include <algorithm>
#include <initializer_list>

namespace reject {
namespace {
using std::string;
using std::string_view;

// Normalize punctuation and common French accents for whole-word matching.
string words(string_view text) {
  string out = " ";
  for (size_t i = 0; i < text.size(); ++i) {
    unsigned char c = text[i];
    if (c == 0xc3 && i + 1 < text.size()) {
      auto accent = static_cast<unsigned char>(text[++i]) | 0x20;
      if (accent >= 0xa0 && accent <= 0xa5)
        c = 'a';
      else if (accent == 0xa7)
        c = 'c';
      else if (accent >= 0xa8 && accent <= 0xab)
        c = 'e';
      else if (accent >= 0xac && accent <= 0xaf)
        c = 'i';
      else if (accent >= 0xb2 && accent <= 0xb6)
        c = 'o';
      else if (accent >= 0xb9 && accent <= 0xbc)
        c = 'u';
    }
    if (c >= 'A' && c <= 'Z')
      c += 'a' - 'A';
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))
      out += char(c);
    else if (out.back() != ' ')
      out += ' ';
  }
  out += ' ';
  return out;
}
bool contains(const string &text, std::initializer_list<const char *> phrases) {
  return std::any_of(phrases.begin(), phrases.end(), [&](auto phrase) {
    return text.find(string(" ") + phrase + " ") != string::npos;
  });
}
} // namespace

string filterReason(string_view mode, string_view sender, string_view subject,
                    string_view preview) {
  if (mode == "off")
    return {};
  const auto from = words(sender), title = words(subject);
  const auto text = from + title + words(preview);
  // Hiring evidence always wins, including account mail from applicant portals.
  if (contains(from, {"greenhouse", "workday", "myworkday", "myworkdayjobs",
                      "lever", "linkedin", "indeed", "ashby", "ashbyhq",
                      "smartrecruiters", "icims", "jobvite", "bamboohr",
                      "recruiting", "careers", "talent"}) ||
      contains(text, {"job",
                      "jobs",
                      "hiring",
                      "recruiter",
                      "recruitment",
                      "recruiting",
                      "interview",
                      "interviews",
                      "application",
                      "applicant",
                      "candidate",
                      "candidates",
                      "applying",
                      "applied",
                      "position",
                      "opportunity",
                      "assessment",
                      "coding challenge",
                      "technical test",
                      "offer letter",
                      "job offer",
                      "employment",
                      "internship",
                      "resume",
                      "next steps",
                      "schedule a call",
                      "unfortunately",
                      "background check",
                      "emploi",
                      "candidature",
                      "candidat",
                      "candidate",
                      "postule",
                      "postuler",
                      "poste",
                      "recrutement",
                      "recruteur",
                      "recruteuse",
                      "entrevue",
                      "entretien",
                      "embauche",
                      "stage",
                      "cv",
                      "test technique",
                      "evaluation",
                      "offre d emploi",
                      "prochaines etapes",
                      "malheureusement",
                      "contrat de travail"}))
    return {};
  // Require clear subject evidence in balanced mode. Footer text alone is weak.
  if (contains(title,
               {"password reset", "reset your password", "verification code",
                "one time passcode", "security code", "mot de passe",
                "code de verification", "code de securite"}))
    return "Account security";
  if (contains(title,
               {"order confirmation", "your receipt", "your order has shipped",
                "out for delivery", "your package", "shipping confirmation",
                "track your order", "confirmation de commande", "votre colis",
                "votre recu", "commande expediee"}))
    return "Shopping or delivery";
  if (contains(title, {"bank statement", "credit card statement",
                       "releve bancaire", "releve de carte de credit"}))
    return "Bank statement";
  if (contains(title, {"promo code", "flash sale", "weekly newsletter",
                       "unsubscribe", "sale ends", "infolettre", "vente eclair",
                       "code promo", "liked your post", "started following you",
                       "a aime votre publication"}))
    return "Promotion or social update";
  return mode == "strict" ? "No hiring signals" : "";
}
} // namespace reject

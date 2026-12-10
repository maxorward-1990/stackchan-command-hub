import { createFileRoute } from "@tanstack/react-router";
import { PersonalityPage } from "@/components/hub/PersonalityPage";
import { hubHead } from "@/lib/hub-head";

export const Route = createFileRoute("/personality")({
  head: () => hubHead("Personlighet", "Byt, ändra och skapa robotens personligheter: hur den är, reaktioner, utseende, väckningsord och vila, plus robotinställningar."),
  component: PersonalityPage,
});

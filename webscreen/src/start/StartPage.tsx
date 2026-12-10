import './StartPage.css'
import GalaxyBackground from './components/GalaxyBackground'
import TechCursor from './components/TechCursor'
import Header from './components/Header'
import HeroTitle from './components/HeroTitle'
import BreathingLight from './components/BreathingLight'
import SocialNav from './components/SocialNav'
import FooterCredit from './components/FooterCredit'

function StartPage() {
  return (
    <>
      <TechCursor />
      <GalaxyBackground />
      <div className="bg-gradient" />
      <Header />
      <HeroTitle />
      <SocialNav />
      <BreathingLight />
      <FooterCredit />
    </>
  )
}

export default StartPage
